/* The GPU renderer over WebGPU. Every primitive is one instance of a quad
   that the shader in shader.h fills. Glyphs come from an atlas that this
   file keeps, and each image is a texture of its own. */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpu.h"
#include "shader.h"

/* The shape numbers of `Primitive` that this file handles itself. */
enum { SHAPE_IMAGE = 6, SHAPE_GLYPH = 7 };

/* The atlas's side and the largest side of an image or a window, in pixels.
   Every WebGPU device supports textures of 8192 pixels a side. */
enum { ATLAS_SIDE = 2048, LARGEST_SIDE = 8192 };

tessera_windows tessera_desktop;

/* A glyph in the atlas: the font, the glyph, the size, the angle it is turned by
   and the quarters of a pixel its origin lies at, and where the atlas holds it. `font` is 0 in an
   empty slot of the table. */
typedef struct { int left, top, width, height; } tessera_glyph_box;

typedef struct {
  int32_t font, glyph;
  float size, turn;
  int quarter;
  tessera_glyph_box box;
  int x, y;
} glyph_slot;

typedef struct {
  WGPUTexture texture;
  WGPUBindGroup group;
} image_texture;

/* The seconds until another try to draw into a surface that shows nothing. */
#define HIDDEN_RETRY 0.1

struct tessera_gpu {
  tessera_windows *windows;
  WGPUInstance instance;
  WGPUSurface surface;
  WGPUAdapter adapter;
  WGPUDevice device;
  WGPUQueue queue;
  WGPUTextureFormat format;
  WGPUPresentMode present_mode;
  uint32_t width, height;
  WGPUBindGroupLayout frame_layout, image_layout;
  WGPURenderPipeline pipeline;
  WGPUBuffer frame_buffer, quad_buffer;
  size_t quad_capacity;
  WGPUTexture atlas;
  WGPUBindGroup frame_group;
  /* The texture of each image, made by its first use, and the blank texture that
     stands in where a quad needs none. */
  image_texture *images;
  size_t image_count;
  image_texture blank;
  /* The glyph table, open addressing over a power of two, and the free space
     of the atlas: a row of glyphs from (atlas_x, atlas_y), and its height. */
  glyph_slot *glyphs;
  size_t glyph_count, glyph_capacity;
  int atlas_x, atlas_y, atlas_row;
  /* Whether the last frame found the surface lost, and when to draw again
     (`tessera_gpu_retry`). */
  bool lost;
  double retry;
  char error[TESSERA_ERROR];
};

static WGPUStringView text(const char *s) { return (WGPUStringView){.data = s, .length = WGPU_STRLEN}; }

static void describe(char *out, const char *what, WGPUStringView detail) {
  size_t length = detail.data == NULL ? 0 : detail.length == WGPU_STRLEN ? strlen(detail.data) : detail.length;
  snprintf(out, TESSERA_ERROR, "%s%s%.*s", what, length > 0 ? ": " : "", (int)(length < 400 ? length : 400), length > 0 ? detail.data : "");
}

static void *larger(void *old, size_t count, size_t size) {
  void *grown = realloc(old, count * size);
  if (grown == NULL) abort();
  return grown;
}

/* wgpu-native starts no thread of its own: it runs each callback inside the
   call that finds the result, on the caller's thread. The callbacks below
   therefore write plain fields. */

/* What a request for an adapter or a device answered. */
typedef struct {
  bool done;
  void *object;
  char *error;
} answer;

static void on_adapter(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void *userdata, void *unused) {
  (void)unused;
  answer *a = userdata;
  a->done = true;
  a->object = adapter;
  if (status != WGPURequestAdapterStatus_Success) describe(a->error, "no GPU can draw here", message);
}

static void on_device(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void *userdata, void *unused) {
  (void)unused;
  answer *a = userdata;
  a->done = true;
  a->object = device;
  if (status != WGPURequestDeviceStatus_Success) describe(a->error, "the GPU refused a device", message);
}

/* Records why the renderer stops. The first reason stays. */
static void report(tessera_gpu *gpu, const char *what, WGPUStringView detail) {
  if (gpu->error[0] == 0) describe(gpu->error, what, detail);
}

static void on_error(WGPUDevice const *device, WGPUErrorType type, WGPUStringView message, void *userdata, void *unused) {
  (void)device, (void)type, (void)unused;
  report(userdata, "the GPU reported an error", message);
}

static void on_lost(WGPUDevice const *device, WGPUDeviceLostReason reason, WGPUStringView message, void *userdata, void *unused) {
  (void)device, (void)unused;
  if (reason != WGPUDeviceLostReason_Destroyed) report(userdata, "the GPU was lost", message);
}

static void *awaited(tessera_gpu *gpu, answer *a) {
  while (!a->done) wgpuInstanceProcessEvents(gpu->instance);
  return a->object;
}

static WGPUTexture new_texture(tessera_gpu *gpu, uint32_t width, uint32_t height, WGPUTextureFormat format, WGPUTextureUsage usage) {
  WGPUTextureDescriptor d = WGPU_TEXTURE_DESCRIPTOR_INIT;
  d.usage = usage;
  d.dimension = WGPUTextureDimension_2D;
  d.size = (WGPUExtent3D){width, height, 1};
  d.format = format;
  return wgpuDeviceCreateTexture(gpu->device, &d);
}

static WGPUBuffer new_buffer(tessera_gpu *gpu, uint64_t size, WGPUBufferUsage usage) {
  WGPUBufferDescriptor d = WGPU_BUFFER_DESCRIPTOR_INIT;
  d.usage = usage;
  d.size = size;
  return wgpuDeviceCreateBuffer(gpu->device, &d);
}

static void write_texture(tessera_gpu *gpu, WGPUTexture texture, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                          const uint8_t *bytes, uint32_t row) {
  WGPUTexelCopyTextureInfo to = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
  to.texture = texture;
  to.origin = (WGPUOrigin3D){x, y, 0};
  WGPUTexelCopyBufferLayout layout = {.offset = 0, .bytesPerRow = row, .rowsPerImage = height};
  WGPUExtent3D size = {width, height, 1};
  wgpuQueueWriteTexture(gpu->queue, &to, bytes, (size_t)row * height, &layout, &size);
}

static image_texture new_image(tessera_gpu *gpu, uint32_t width, uint32_t height, const uint8_t *rgba) {
  image_texture made;
  made.texture = new_texture(gpu, width, height, WGPUTextureFormat_RGBA8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
  write_texture(gpu, made.texture, 0, 0, width, height, rgba, width * 4);
  WGPUTextureView view = wgpuTextureCreateView(made.texture, NULL);
  WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
  entry.binding = 0;
  entry.textureView = view;
  WGPUBindGroupDescriptor d = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  d.layout = gpu->image_layout;
  d.entryCount = 1;
  d.entries = &entry;
  made.group = wgpuDeviceCreateBindGroup(gpu->device, &d);
  wgpuTextureViewRelease(view);
  return made;
}

static void free_image(image_texture image) {
  if (image.group != NULL) wgpuBindGroupRelease(image.group);
  if (image.texture != NULL) wgpuTextureRelease(image.texture);
}

static WGPUBindGroupLayoutEntry texture_entry(uint32_t binding) {
  WGPUBindGroupLayoutEntry e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
  e.binding = binding;
  e.visibility = WGPUShaderStage_Fragment;
  e.texture.sampleType = WGPUTextureSampleType_Float;
  e.texture.viewDimension = WGPUTextureViewDimension_2D;
  return e;
}

static WGPUBindGroupLayout new_layout(tessera_gpu *gpu, const WGPUBindGroupLayoutEntry *entries, size_t count) {
  WGPUBindGroupLayoutDescriptor d = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
  d.entryCount = count;
  d.entries = entries;
  return wgpuDeviceCreateBindGroupLayout(gpu->device, &d);
}

static WGPURenderPipeline new_pipeline(tessera_gpu *gpu) {
  WGPUShaderSourceWGSL source = WGPU_SHADER_SOURCE_WGSL_INIT;
  source.code = text(tessera_shader);
  WGPUShaderModuleDescriptor shader = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
  shader.nextInChain = &source.chain;
  WGPUShaderModule module = wgpuDeviceCreateShaderModule(gpu->device, &shader);

  WGPUBindGroupLayout groups[] = {gpu->frame_layout, gpu->image_layout};
  WGPUPipelineLayoutDescriptor layout_of = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
  layout_of.bindGroupLayoutCount = 2;
  layout_of.bindGroupLayouts = groups;
  WGPUPipelineLayout layout = wgpuDeviceCreatePipelineLayout(gpu->device, &layout_of);

  WGPUVertexAttribute attributes[8];
  for (uint32_t i = 0; i < 8; i++) {
    attributes[i] = (WGPUVertexAttribute)WGPU_VERTEX_ATTRIBUTE_INIT;
    attributes[i].format = WGPUVertexFormat_Float32x4;
    attributes[i].offset = i * 16;
    attributes[i].shaderLocation = i;
  }
  attributes[6].format = WGPUVertexFormat_Float32x3;
  attributes[6].offset = offsetof(tessera_quad, stroke);
  attributes[7].format = WGPUVertexFormat_Sint32x2;
  attributes[7].offset = offsetof(tessera_quad, shape);
  WGPUVertexBufferLayout quads = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
  quads.stepMode = WGPUVertexStepMode_Instance;
  quads.arrayStride = sizeof(tessera_quad);
  quads.attributeCount = 8;
  quads.attributes = attributes;

  /* The shader's colours are premultiplied. */
  WGPUBlendComponent over = {
      .operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha};
  WGPUBlendState blend = {.color = over, .alpha = over};
  WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
  target.format = gpu->format;
  target.blend = &blend;
  target.writeMask = WGPUColorWriteMask_All;
  WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
  fragment.module = module;
  fragment.entryPoint = text("fragment");
  fragment.targetCount = 1;
  fragment.targets = &target;

  WGPURenderPipelineDescriptor d = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  d.layout = layout;
  d.vertex.module = module;
  d.vertex.entryPoint = text("vertex");
  d.vertex.bufferCount = 1;
  d.vertex.buffers = &quads;
  d.primitive.topology = WGPUPrimitiveTopology_TriangleStrip;
  d.fragment = &fragment;
  WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(gpu->device, &d);
  wgpuPipelineLayoutRelease(layout);
  wgpuShaderModuleRelease(module);
  return pipeline;
}

/* How frames reach the display. Fifo waits for the display, which paces the
   consecutive frames of the desktop runner. A host's timer paces an embedded view, and a wait
   would hold up the host's own window, so a mode that never waits comes
   first there. Mailbox shows whole frames only, and Immediate may tear. */
static WGPUPresentMode choose_present_mode(const WGPUSurfaceCapabilities *can, bool paced) {
  WGPUPresentMode chosen = WGPUPresentMode_Fifo;
  for (size_t i = 0; !paced && i < can->presentModeCount; i++) {
    if (can->presentModes[i] == WGPUPresentMode_Mailbox) return WGPUPresentMode_Mailbox;
    if (can->presentModes[i] == WGPUPresentMode_Immediate) chosen = WGPUPresentMode_Immediate;
  }
  return chosen;
}

/* The surface's format whose bytes the display shows as they are, since the
   shader's colours are sRGB values already. */
static bool choose_format(tessera_gpu *gpu, bool paced, char *error) {
  gpu->format = WGPUTextureFormat_RGBA8Unorm;
  if (gpu->surface == NULL) return true;
  WGPUSurfaceCapabilities can = WGPU_SURFACE_CAPABILITIES_INIT;
  bool found = false;
  gpu->present_mode = WGPUPresentMode_Fifo;
  if (wgpuSurfaceGetCapabilities(gpu->surface, gpu->adapter, &can) == WGPUStatus_Success) {
    gpu->present_mode = choose_present_mode(&can, paced);
    for (size_t i = 0; i < can.formatCount && !found; i++)
      if (can.formats[i] == WGPUTextureFormat_BGRA8Unorm || can.formats[i] == WGPUTextureFormat_RGBA8Unorm) {
        gpu->format = can.formats[i];
        found = true;
      }
  }
  wgpuSurfaceCapabilitiesFreeMembers(can);
  if (!found) describe(error, "the window has no 8-bit colour format", text(""));
  return found;
}

/* Opens a device on `gpu->adapter` that can draw into the surface. */
static bool open_adapter(tessera_gpu *gpu, bool paced, char *error) {
  answer device = {.error = error};
  WGPUDeviceDescriptor wanted = WGPU_DEVICE_DESCRIPTOR_INIT;
  wanted.uncapturedErrorCallbackInfo.callback = on_error;
  wanted.uncapturedErrorCallbackInfo.userdata1 = gpu;
  wanted.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
  wanted.deviceLostCallbackInfo.callback = on_lost;
  wanted.deviceLostCallbackInfo.userdata1 = gpu;
  WGPURequestDeviceCallbackInfo when_device = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
  when_device.mode = WGPUCallbackMode_AllowSpontaneous;
  when_device.callback = on_device;
  when_device.userdata1 = &device;
  wgpuAdapterRequestDevice(gpu->adapter, &wanted, when_device);
  gpu->device = awaited(gpu, &device);
  if (gpu->device == NULL) return false;
  if (!choose_format(gpu, paced, error)) {
    wgpuDeviceRelease(gpu->device);
    gpu->device = NULL;
    return false;
  }
  gpu->queue = wgpuDeviceGetQueue(gpu->device);
  return true;
}

/* Opens the first other adapter that can draw into the surface. One GPU is an
   adapter for each interface that reaches it, such as Vulkan and Direct3D 12,
   and a driver may fail in one of them only. When none opens, `error` keeps the
   first adapter's reason. */
static bool open_other(tessera_gpu *gpu, bool paced, char *error) {
  /* Each call looks for the adapters anew and the second takes no limit, so the
     list has room for some that appear in between. */
  size_t room = wgpuInstanceEnumerateAdapters(gpu->instance, NULL, NULL) + 16;
  WGPUAdapter *all = calloc(room, sizeof *all);
  if (all == NULL) abort();
  size_t count = wgpuInstanceEnumerateAdapters(gpu->instance, NULL, all);
  for (size_t i = 0; i < count; i++) {
    if (gpu->device != NULL) {
      wgpuAdapterRelease(all[i]);
      continue;
    }
    char ignored[TESSERA_ERROR] = "";
    wgpuAdapterRelease(gpu->adapter);
    gpu->adapter = all[i];
    open_adapter(gpu, paced, ignored);
  }
  free(all);
  if (gpu->device == NULL) return false;
  /* The adapter that failed may have reported its device as lost. */
  gpu->error[0] = 0;
  error[0] = 0;
  return true;
}

static bool open_device(tessera_gpu *gpu, WGPUChainedStruct *surface_source, bool paced, char *error) {
  gpu->instance = wgpuCreateInstance(NULL);
  if (surface_source != NULL) {
    WGPUSurfaceDescriptor d = WGPU_SURFACE_DESCRIPTOR_INIT;
    d.nextInChain = surface_source;
    gpu->surface = wgpuInstanceCreateSurface(gpu->instance, &d);
    if (gpu->surface == NULL) return describe(error, "the window gives the GPU no surface", text("")), false;
  }
  answer adapter = {.error = error};
  WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
  options.compatibleSurface = gpu->surface;
  WGPURequestAdapterCallbackInfo when_adapter = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
  when_adapter.mode = WGPUCallbackMode_AllowSpontaneous;
  when_adapter.callback = on_adapter;
  when_adapter.userdata1 = &adapter;
  wgpuInstanceRequestAdapter(gpu->instance, &options, when_adapter);
  gpu->adapter = awaited(gpu, &adapter);
  if (gpu->adapter == NULL) return false;

  return open_adapter(gpu, paced, error) || open_other(gpu, paced, error);
}

tessera_gpu *tessera_gpu_new(tessera_windows *windows, WGPUChainedStruct *surface_source, bool paced, char *error) {
  tessera_gpu *gpu = calloc(1, sizeof *gpu);
  if (gpu == NULL) abort();
  gpu->windows = windows;
  error[0] = 0;
  if (!open_device(gpu, surface_source, paced, error)) {
    if (error[0] == 0) describe(error, "no GPU can draw here", text(""));
    tessera_gpu_free(gpu);
    return NULL;
  }
  WGPUBindGroupLayoutEntry frame[2] = {WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT, texture_entry(1)};
  frame[0].binding = 0;
  frame[0].visibility = WGPUShaderStage_Vertex;
  frame[0].buffer.type = WGPUBufferBindingType_Uniform;
  frame[0].buffer.minBindingSize = 8;
  gpu->frame_layout = new_layout(gpu, frame, 2);
  WGPUBindGroupLayoutEntry image = texture_entry(0);
  gpu->image_layout = new_layout(gpu, &image, 1);
  gpu->pipeline = new_pipeline(gpu);
  gpu->frame_buffer = new_buffer(gpu, 8, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
  gpu->atlas = new_texture(gpu, ATLAS_SIDE, ATLAS_SIDE, WGPUTextureFormat_R8Unorm, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
  WGPUTextureView atlas = wgpuTextureCreateView(gpu->atlas, NULL);
  WGPUBindGroupEntry entries[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
  entries[0].binding = 0;
  entries[0].buffer = gpu->frame_buffer;
  entries[0].size = 8;
  entries[1].binding = 1;
  entries[1].textureView = atlas;
  WGPUBindGroupDescriptor group = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  group.layout = gpu->frame_layout;
  group.entryCount = 2;
  group.entries = entries;
  gpu->frame_group = wgpuDeviceCreateBindGroup(gpu->device, &group);
  wgpuTextureViewRelease(atlas);
  gpu->blank = new_image(gpu, 1, 1, (const uint8_t[4]){0, 0, 0, 0});
  if (gpu->error[0] != 0) {
    snprintf(error, TESSERA_ERROR, "%s", gpu->error);
    tessera_gpu_free(gpu);
    return NULL;
  }
  return gpu;
}

void tessera_gpu_free(tessera_gpu *gpu) {
  if (gpu == NULL) return;
  for (size_t i = 0; i < gpu->image_count; i++) free_image(gpu->images[i]);
  free_image(gpu->blank);
  free(gpu->images);
  free(gpu->glyphs);
  if (gpu->frame_group != NULL) wgpuBindGroupRelease(gpu->frame_group);
  if (gpu->atlas != NULL) wgpuTextureRelease(gpu->atlas);
  if (gpu->quad_buffer != NULL) wgpuBufferRelease(gpu->quad_buffer);
  if (gpu->frame_buffer != NULL) wgpuBufferRelease(gpu->frame_buffer);
  if (gpu->pipeline != NULL) wgpuRenderPipelineRelease(gpu->pipeline);
  if (gpu->image_layout != NULL) wgpuBindGroupLayoutRelease(gpu->image_layout);
  if (gpu->frame_layout != NULL) wgpuBindGroupLayoutRelease(gpu->frame_layout);
  if (gpu->surface != NULL) {
    if (gpu->width > 0) wgpuSurfaceUnconfigure(gpu->surface);
    wgpuSurfaceRelease(gpu->surface);
  }
  if (gpu->queue != NULL) wgpuQueueRelease(gpu->queue);
  if (gpu->device != NULL) wgpuDeviceRelease(gpu->device);
  if (gpu->adapter != NULL) wgpuAdapterRelease(gpu->adapter);
  if (gpu->instance != NULL) wgpuInstanceRelease(gpu->instance);
  free(gpu);
}

const char *tessera_gpu_error(const tessera_gpu *gpu) { return gpu->error[0] == 0 ? NULL : gpu->error; }

/* Glyphs. */

static size_t glyph_place(const glyph_slot *slots, size_t capacity, int32_t font, int32_t glyph, float size, float turn, int quarter) {
  uint32_t bits, turned;
  memcpy(&bits, &size, sizeof bits);
  memcpy(&turned, &turn, sizeof turned);
  uint64_t hash = ((uint64_t)(uint32_t)glyph << 32 | bits) ^ ((uint64_t)(uint32_t)font << 4 | (uint64_t)quarter) * 0x9E3779B97F4A7C15u;
  hash ^= (uint64_t)turned * 0x94D049BB133111EBu;
  hash = (hash ^ hash >> 31) * 0xBF58476D1CE4E5B9u;
  size_t at = (size_t)(hash ^ hash >> 29) & (capacity - 1);
  while (slots[at].font != 0 &&
         !(slots[at].font == font && slots[at].glyph == glyph && slots[at].size == size && slots[at].turn == turn &&
           slots[at].quarter == quarter))
    at = (at + 1) & (capacity - 1);
  return at;
}

static void forget_glyphs(tessera_gpu *gpu) {
  if (gpu->glyphs != NULL) memset(gpu->glyphs, 0, gpu->glyph_capacity * sizeof *gpu->glyphs);
  gpu->glyph_count = 0;
  gpu->atlas_x = gpu->atlas_y = gpu->atlas_row = 0;
}

static void grow_glyphs(tessera_gpu *gpu) {
  if (gpu->glyph_count * 2 < gpu->glyph_capacity) return;
  size_t capacity = gpu->glyph_capacity == 0 ? 256 : gpu->glyph_capacity * 2;
  glyph_slot *slots = calloc(capacity, sizeof *slots);
  if (slots == NULL) abort();
  for (size_t i = 0; i < gpu->glyph_capacity; i++) {
    glyph_slot *g = &gpu->glyphs[i];
    if (g->font != 0) slots[glyph_place(slots, capacity, g->font, g->glyph, g->size, g->turn, g->quarter)] = *g;
  }
  free(gpu->glyphs);
  gpu->glyphs = slots;
  gpu->glyph_capacity = capacity;
}

/* Finds a free place of the atlas for `box`, one pixel apart from its
   neighbours. */
static bool take_place(tessera_gpu *gpu, tessera_glyph_box box, int *x, int *y) {
  if (gpu->atlas_x + box.width > ATLAS_SIDE) {
    gpu->atlas_x = 0;
    gpu->atlas_y += gpu->atlas_row;
    gpu->atlas_row = 0;
  }
  if (gpu->atlas_y + box.height > ATLAS_SIDE) return false;
  *x = gpu->atlas_x;
  *y = gpu->atlas_y;
  gpu->atlas_x += box.width + 1;
  if (box.height + 1 > gpu->atlas_row) gpu->atlas_row = box.height + 1;
  return true;
}

/* Whether `q` is a glyph that `prepare` looks for in the atlas, and the
   quarters of a pixel its origin lies at: across in the low two bits, and down
   in the two above. `r1` is the angle it is turned by. */
static bool wants_glyph(const tessera_quad *q, int *quarter) {
  if (q->shape != SHAPE_GLYPH || !(fabsf(q->x0) <= 1e6f && fabsf(q->y0) <= 1e6f) || !isfinite(q->r1) || q->font < 1) return false;
  *quarter = ((int)((q->x0 - floorf(q->x0)) * 4.0f) & 3) | ((int)((q->y0 - floorf(q->y0)) * 4.0f) & 3) << 2;
  return true;
}

static glyph_slot *slot_of(tessera_gpu *gpu, const tessera_quad *q, int quarter) {
  return &gpu->glyphs[glyph_place(gpu->glyphs, gpu->glyph_capacity, q->font, q->glyph, q->r0, q->r1, quarter)];
}

static int32_t read_int(const uint8_t *at) {
  return (int32_t)((uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24);
}

/* Puts the glyph of `q` into the atlas, from the bytes that `glyphCoverage`
   in font.zn describes. False when the atlas is full. A glyph without
   pixels, or larger than the whole atlas, gets a box of no width. */
static bool add_glyph(tessera_gpu *gpu, const tessera_quad *q, int quarter, zane_bytes coverage) {
  glyph_slot made = {.font = q->font, .glyph = q->glyph, .size = q->r0, .turn = q->r1, .quarter = quarter};
  if (coverage.size > 16) {
    tessera_glyph_box box = {read_int(coverage.data), read_int(coverage.data + 4), read_int(coverage.data + 8), read_int(coverage.data + 12)};
    if (box.width > 0 && box.height > 0 && box.width <= ATLAS_SIDE && box.height <= ATLAS_SIDE &&
        (size_t)box.width * (size_t)box.height == coverage.size - 16) {
      if (!take_place(gpu, box, &made.x, &made.y)) return false;
      made.box = box;
      write_texture(gpu, gpu->atlas, (uint32_t)made.x, (uint32_t)made.y, (uint32_t)box.width, (uint32_t)box.height, coverage.data + 16,
                    (uint32_t)box.width);
    }
  }
  grow_glyphs(gpu);
  *slot_of(gpu, q, quarter) = made;
  gpu->glyph_count++;
  return true;
}

/* A list of quads ready to draw. */
typedef struct {
  tessera_quad *quads;
  size_t count;
} prepared;

static float limited(float v) { return v < -1e6f ? -1e6f : v > 1e6f ? 1e6f : v; }

/* The quads of `list` that cover a pixel. A glyph's box becomes its pixels,
   and its `gx0` and `gy0` its place in the atlas. The clip's infinite sides
   become finite, since a WGSL compiler may assume that no value is infinite. */
static prepared prepare(tessera_gpu *gpu, zane_span list) {
  prepared out = {larger(NULL, list.count + 1, sizeof(tessera_quad)), 0};
  const tessera_quad *from = list.data;
  for (size_t i = 0; i < list.count; i++) {
    tessera_quad q = from[i];
    if (!(isfinite(q.x0) && isfinite(q.y0) && isfinite(q.x1) && isfinite(q.y1))) continue;
    q.cx0 = limited(q.cx0), q.cy0 = limited(q.cy0), q.cx1 = limited(q.cx1), q.cy1 = limited(q.cy1);
    if (!(q.cx0 < q.cx1 && q.cy0 < q.cy1)) continue;
    if (q.shape == SHAPE_IMAGE && (q.image < 1 || (size_t)q.image > gpu->windows->image_count)) continue;
    if (q.shape == SHAPE_GLYPH) {
      int quarter;
      if (gpu->glyph_capacity == 0 || !wants_glyph(&q, &quarter)) continue;
      const glyph_slot *glyph = slot_of(gpu, &q, quarter);
      if (glyph->font == 0 || glyph->box.width == 0) continue;
      float left = floorf(q.x0);
      q.x0 = left + (float)glyph->box.left;
      q.y0 = floorf(q.y0) + (float)glyph->box.top;
      q.x1 = q.x0 + (float)glyph->box.width;
      q.y1 = q.y0 + (float)glyph->box.height;
      q.gx0 = (float)glyph->x;
      q.gy0 = (float)glyph->y;
    }
    out.quads[out.count++] = q;
  }
  return out;
}

static WGPUBindGroup image_group(tessera_gpu *gpu, int32_t number) {
  size_t i = (size_t)number - 1;
  if (i >= gpu->image_count) {
    gpu->images = larger(gpu->images, gpu->windows->image_count, sizeof *gpu->images);
    memset(gpu->images + gpu->image_count, 0, (gpu->windows->image_count - gpu->image_count) * sizeof *gpu->images);
    gpu->image_count = gpu->windows->image_count;
  }
  if (gpu->images[i].group == NULL) {
    tessera_image image = gpu->windows->images[i];
    gpu->images[i] = new_image(gpu, image.width, image.height, image.rgba);
  }
  return gpu->images[i].group;
}

/* Draws `list` into `view` over `background`, and copies `texture` to
   `readback` when there is one. */
static void draw(tessera_gpu *gpu, WGPUTextureView view, WGPUColor background, zane_span list, WGPUTexture texture, WGPUBuffer readback) {
  prepared ready = prepare(gpu, list);
  const float size[2] = {(float)gpu->width, (float)gpu->height};
  wgpuQueueWriteBuffer(gpu->queue, gpu->frame_buffer, 0, size, sizeof size);
  if (ready.count > gpu->quad_capacity) {
    if (gpu->quad_buffer != NULL) wgpuBufferRelease(gpu->quad_buffer);
    gpu->quad_capacity = ready.count * 2;
    gpu->quad_buffer = new_buffer(gpu, gpu->quad_capacity * sizeof(tessera_quad), WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst);
  }
  if (ready.count > 0) wgpuQueueWriteBuffer(gpu->queue, gpu->quad_buffer, 0, ready.quads, ready.count * sizeof(tessera_quad));

  WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(gpu->device, NULL);
  WGPURenderPassColorAttachment to = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  to.view = view;
  to.loadOp = WGPULoadOp_Clear;
  to.storeOp = WGPUStoreOp_Store;
  to.clearValue = background;
  WGPURenderPassDescriptor d = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  d.colorAttachmentCount = 1;
  d.colorAttachments = &to;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &d);
  if (ready.count > 0) {
    wgpuRenderPassEncoderSetPipeline(pass, gpu->pipeline);
    wgpuRenderPassEncoderSetBindGroup(pass, 0, gpu->frame_group, 0, NULL);
    wgpuRenderPassEncoderSetVertexBuffer(pass, 0, gpu->quad_buffer, 0, ready.count * sizeof(tessera_quad));
  }
  /* One draw for each run of quads that sample the same image. */
  for (size_t start = 0; start < ready.count;) {
    int32_t image = ready.quads[start].shape == SHAPE_IMAGE ? ready.quads[start].image : 0;
    size_t end = start + 1;
    for (; end < ready.count; end++) {
      if (ready.quads[end].shape != SHAPE_IMAGE) continue;
      if (image == 0) image = ready.quads[end].image;
      if (ready.quads[end].image != image) break;
    }
    wgpuRenderPassEncoderSetBindGroup(pass, 1, image == 0 ? gpu->blank.group : image_group(gpu, image), 0, NULL);
    wgpuRenderPassEncoderDraw(pass, 4, (uint32_t)(end - start), 0, (uint32_t)start);
    start = end;
  }
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
  if (readback != NULL) {
    WGPUTexelCopyTextureInfo source = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    source.texture = texture;
    WGPUTexelCopyBufferInfo target = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
    target.buffer = readback;
    target.layout.bytesPerRow = (gpu->width * 4 + 255) / 256 * 256;
    target.layout.rowsPerImage = gpu->height;
    WGPUExtent3D whole = {gpu->width, gpu->height, 1};
    wgpuCommandEncoderCopyTextureToBuffer(encoder, &source, &target, &whole);
  }
  WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, NULL);
  wgpuQueueSubmit(gpu->queue, 1, &commands);
  wgpuCommandBufferRelease(commands);
  wgpuCommandEncoderRelease(encoder);
  free(ready.quads);
}

/* Whether the window of the surface still exists. A host may destroy its
   window at any time, and configuring a surface without one ends the
   process. */
static bool has_window(tessera_gpu *gpu) {
  WGPUSurfaceCapabilities can = WGPU_SURFACE_CAPABILITIES_INIT;
  bool found = wgpuSurfaceGetCapabilities(gpu->surface, gpu->adapter, &can) == WGPUStatus_Success && can.formatCount > 0;
  wgpuSurfaceCapabilitiesFreeMembers(can);
  return found;
}

void tessera_gpu_resize(tessera_gpu *gpu, uint32_t width, uint32_t height) {
  if (width > LARGEST_SIDE) width = LARGEST_SIDE;
  if (height > LARGEST_SIDE) height = LARGEST_SIDE;
  if (width == 0 || height == 0) return;
  gpu->width = width;
  gpu->height = height;
  if (!has_window(gpu)) return;
  WGPUSurfaceConfiguration c = WGPU_SURFACE_CONFIGURATION_INIT;
  c.device = gpu->device;
  c.format = gpu->format;
  c.usage = WGPUTextureUsage_RenderAttachment;
  c.width = width;
  c.height = height;
  c.presentMode = gpu->present_mode;
  wgpuSurfaceConfigure(gpu->surface, &c);
}

double tessera_gpu_retry(const tessera_gpu *gpu) { return gpu->retry; }

void tessera_gpu_present(tessera_gpu *gpu, zane_span quads) {
  gpu->retry = HIDDEN_RETRY;
  if (gpu->width == 0) return;
  WGPUSurfaceTexture current = WGPU_SURFACE_TEXTURE_INIT;
  wgpuSurfaceGetCurrentTexture(gpu->surface, &current);
  if (current.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
      current.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
    if (current.texture != NULL) wgpuTextureRelease(current.texture);
    bool lost = current.status == WGPUSurfaceGetCurrentTextureStatus_Lost;
    if (lost && gpu->lost)
      report(gpu, "the GPU lost the window's surface", text(""));
    else if (lost || current.status == WGPUSurfaceGetCurrentTextureStatus_Outdated) {
      /* The window changed under the surface. The next frame draws into a
         surface configured again. */
      tessera_gpu_resize(gpu, gpu->width, gpu->height);
      gpu->retry = 0.0;
    }
    else if (current.status == WGPUSurfaceGetCurrentTextureStatus_Error)
      report(gpu, "the GPU cannot draw into the window", text(""));
    /* After a timeout, or for a hidden window, a later frame may draw. */
    gpu->lost = lost;
    return;
  }
  gpu->lost = false;
  gpu->retry = INFINITY;
  WGPUTextureView view = wgpuTextureCreateView(current.texture, NULL);
  draw(gpu, view, (WGPUColor){0, 0, 0, 1}, quads, NULL, NULL);
  wgpuTextureViewRelease(view);
  if (wgpuSurfacePresent(gpu->surface) != WGPUStatus_Success) report(gpu, "the GPU cannot show the window's frame", text(""));
  wgpuTextureRelease(current.texture);
}

/* The foreign verbs that need no window. */

int32_t tessera_load_image(tessera_windows *windows, int32_t width, int32_t height, zane_bytes rgba) {
  if (width < 1 || height < 1 || width > LARGEST_SIDE || height > LARGEST_SIDE || windows->image_count >= INT32_MAX) return 0;
  size_t size = (size_t)width * (size_t)height * 4;
  if (rgba.size < size) return 0;
  tessera_image image = {(uint32_t)width, (uint32_t)height, larger(NULL, size, 1)};
  memcpy(image.rgba, rgba.data, size);
  windows->images = larger(windows->images, windows->image_count + 1, sizeof image);
  windows->images[windows->image_count++] = image;
  return (int32_t)windows->image_count;
}

int32_t tessera_load_font(tessera_windows *windows, zane_bytes file) {
  uint8_t *copy = larger(NULL, file.size + 1, 1);
  if (file.size > 0) memcpy(copy, file.data, file.size);
  windows->fonts = larger(windows->fonts, windows->font_count + 1, sizeof *windows->fonts);
  windows->fonts[windows->font_count++] = (tessera_font){copy, file.size};
  return (int32_t)windows->font_count + 1;
}

void tessera_present(tessera_windows *windows, zane_span quads) {
  if (windows->window != NULL) tessera_gpu_present(windows->window, quads);
}

static zane_bytes failed(tessera_windows *windows, const char *reason) {
  snprintf(windows->failure, TESSERA_ERROR, "%s", reason);
  return (zane_bytes){NULL, 0};
}

zane_bytes tessera_failure(const tessera_windows *windows) {
  return (zane_bytes){(const uint8_t *)windows->failure, strlen(windows->failure)};
}

bool tessera_offscreen(tessera_windows *windows) {
  if (windows->offscreen == NULL) {
    char error[TESSERA_ERROR];
    windows->offscreen = tessera_gpu_new(windows, NULL, false, error);
    if (windows->offscreen == NULL) failed(windows, error);
  }
  return windows->offscreen != NULL;
}

static tessera_gpu *gpu_of(tessera_windows *windows, bool offscreen) { return offscreen ? windows->offscreen : windows->window; }

int32_t tessera_missing(tessera_windows *windows, zane_span quads, int32_t after, bool offscreen) {
  tessera_gpu *gpu = gpu_of(windows, offscreen);
  if (gpu == NULL || after < 0) return 0;
  const tessera_quad *list = quads.data;
  for (size_t i = (size_t)after; i < quads.count && i < INT32_MAX; i++) {
    int quarter;
    if (wants_glyph(&list[i], &quarter) && (gpu->glyph_capacity == 0 || slot_of(gpu, &list[i], quarter)->font == 0)) return (int32_t)i + 1;
  }
  return 0;
}

bool tessera_place(tessera_windows *windows, zane_span quads, int32_t index, zane_bytes coverage, bool offscreen) {
  tessera_gpu *gpu = gpu_of(windows, offscreen);
  if (gpu == NULL || index < 1 || (size_t)index > quads.count) return true;
  const tessera_quad *q = (const tessera_quad *)quads.data + (index - 1);
  int quarter;
  return !wants_glyph(q, &quarter) || add_glyph(gpu, q, quarter, coverage);
}

void tessera_forget(tessera_windows *windows, bool offscreen) {
  tessera_gpu *gpu = gpu_of(windows, offscreen);
  if (gpu != NULL) forget_glyphs(gpu);
}

zane_bytes tessera_font_file(const tessera_windows *windows, int32_t number) {
  zane_bytes file = {NULL, 0};
  if (number > 1 && (size_t)number - 2 < windows->font_count) {
    file.data = windows->fonts[number - 2].data;
    file.size = windows->fonts[number - 2].size;
  }
  return file;
}

static void on_mapped(WGPUMapAsyncStatus status, WGPUStringView message, void *userdata, void *unused) {
  (void)message, (void)unused;
  *(int *)userdata = status == WGPUMapAsyncStatus_Success ? 1 : -1;
}

zane_bytes tessera_render(tessera_windows *windows, zane_span quads, int32_t width, int32_t height) {
  if (width < 1 || height < 1 || width > LARGEST_SIDE || height > LARGEST_SIDE) return failed(windows, "an image has from 1 to 8192 pixels a side");
  tessera_gpu *gpu = windows->offscreen;
  if (gpu == NULL) return failed(windows, "the renderer for images is not open");
  gpu->width = (uint32_t)width;
  gpu->height = (uint32_t)height;
  size_t row = ((size_t)width * 4 + 255) / 256 * 256, size = row * (size_t)height;
  WGPUTexture texture = new_texture(gpu, gpu->width, gpu->height, gpu->format, WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc);
  WGPUTextureView view = wgpuTextureCreateView(texture, NULL);
  WGPUBuffer readback = new_buffer(gpu, size, WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead);
  draw(gpu, view, (WGPUColor){0, 0, 0, 0}, quads, texture, readback);
  int mapped = 0;
  WGPUBufferMapCallbackInfo when = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
  when.mode = WGPUCallbackMode_AllowSpontaneous;
  when.callback = on_mapped;
  when.userdata1 = &mapped;
  wgpuBufferMapAsync(readback, WGPUMapMode_Read, 0, size, when);
  while (mapped == 0) wgpuDevicePoll(gpu->device, true, NULL);
  zane_bytes out;
  if (mapped < 0 || gpu->error[0] != 0) {
    out = failed(windows, gpu->error[0] != 0 ? gpu->error : "the GPU gave no pixels back");
    tessera_gpu_free(gpu);
    windows->offscreen = NULL;
  } else {
    const uint8_t *from = wgpuBufferGetConstMappedRange(readback, 0, size);
    out.size = (size_t)width * (size_t)height * 4;
    uint8_t *to = zane_bytes_alloc(out.size);
    out.data = to;
    for (int32_t y = 0; y < height; y++)
      for (int32_t x = 0; x < width; x++, to += 4) {
        const uint8_t *p = from + (size_t)y * row + (size_t)x * 4;
        unsigned alpha = p[3];
        for (int c = 0; c < 3; c++) {
          unsigned straight = alpha == 0 ? 0 : (p[c] * 255u + alpha / 2) / alpha;
          to[c] = (uint8_t)(straight > 255 ? 255 : straight);
        }
        to[3] = (uint8_t)alpha;
      }
    wgpuBufferUnmap(readback);
  }
  wgpuBufferRelease(readback);
  wgpuTextureViewRelease(view);
  wgpuTextureRelease(texture);
  return out;
}
