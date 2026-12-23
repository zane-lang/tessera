/* A view of pugl and the renderer that draws into it. */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pugl/pugl.h>
#include <pugl/stub.h>

#include "view.h"

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#elif defined(__APPLE__)
/* The archive libpugl-macos-ARCH.a adds these to pugl: a backend whose view
   draws through a Metal layer, and that layer (native/metal.h). */
const PuglBackend *tessera_metal_backend(void);
void *tessera_metal_layer(const PuglView *view);
#endif

/* The logical pixels one line of scrolling covers. */
#define LINE_HEIGHT 48.0

/* `kind` of `tessera_event`. */
enum { MOTION = 1, PRESS, RELEASE, WHEEL, KEY_DOWN, KEY_UP, TEXT };

static void add_event(tessera_view *v, int32_t kind, int32_t code, double x, double y) {
  if (v->event_count == v->event_capacity) {
    v->event_capacity = v->event_capacity * 2 + 64;
    tessera_event *grown = realloc(v->events, v->event_capacity * sizeof *grown);
    if (grown == NULL) abort();
    v->events = grown;
  }
  v->events[v->event_count++] = (tessera_event){kind, code, x, y};
}

/* The code of a pugl key in `KeyPress`. A key that types a character has the
   character's code point. pugl numbers the others from U+E000, inside
   Unicode's private use area; they move past the last code point, so that
   the keys input.zn names begin at 1114112 with End. The keys before End
   follow the last pugl key. */
static int32_t key_code(uint32_t key) {
  if (key < PUGL_KEY_F1 || key > PUGL_KEY_PAD_DIVIDE) return (int32_t)key;
  if (key >= PUGL_KEY_END) return (int32_t)(key - PUGL_KEY_END) + 1114112;
  return (int32_t)(key - PUGL_KEY_F1) + 1114112 + 256;
}

/* The number of a pugl mouse button in `MouseButton`, which are equal but for
   the start, or 0 for a button Zane has no name for. */
static int32_t button_number(uint32_t button) { return button <= 2 ? (int32_t)button + 1 : 0; }

void tessera_view_event(tessera_view *v, const PuglEvent *event) {
  switch (event->type) {
    case PUGL_CONFIGURE:
      v->scale = v->host_scale > 0.0 ? v->host_scale : event->configure.scale > 0.0 ? event->configure.scale : 1.0;
      if (v->gpu != NULL && (event->configure.width != v->width || event->configure.height != v->height))
        tessera_gpu_resize(v->gpu, event->configure.width, event->configure.height);
      v->width = event->configure.width;
      v->height = event->configure.height;
      break;
    case PUGL_MOTION:
      add_event(v, MOTION, 0, event->motion.x / v->scale, event->motion.y / v->scale);
      break;
    case PUGL_BUTTON_PRESS:
    case PUGL_BUTTON_RELEASE:
      if (event->type == PUGL_BUTTON_PRESS) puglGrabFocus(v->view);
      if (button_number(event->button.button) != 0)
        add_event(v, event->type == PUGL_BUTTON_PRESS ? PRESS : RELEASE, button_number(event->button.button), event->button.x / v->scale,
                  event->button.y / v->scale);
      break;
    case PUGL_SCROLL:
      /* pugl counts up as positive, and `Event.wheel` down. */
      add_event(v, WHEEL, 0, event->scroll.dx * LINE_HEIGHT, -event->scroll.dy * LINE_HEIGHT);
      break;
    case PUGL_KEY_PRESS:
    case PUGL_KEY_RELEASE:
      if (event->key.key != 0) add_event(v, event->type == PUGL_KEY_PRESS ? KEY_DOWN : KEY_UP, key_code(event->key.key), 0, 0);
      break;
    case PUGL_TEXT:
      /* Enter, Backspace and other control characters are keys, not text. */
      if (event->text.character >= 32 && event->text.character != 127) add_event(v, TEXT, (int32_t)event->text.character, 0, 0);
      break;
    default:
      break;
  }
}

bool tessera_view_connect(tessera_view *v, PuglWorldType type, void *handle, PuglEventFunc on_event, char *error) {
  v->world = puglNewWorld(type, 0);
  if (v->world == NULL) {
    snprintf(error, TESSERA_ERROR, "the window system gives no windows; on Linux a window needs an X11 display");
    return false;
  }
  char name[32] = "tessera";
  /* Windows can look a window class up by its name alone, and each plugin of
     a process holds its own copy of pugl. The address of a global differs
     between them, so no plugin's window runs the code of another. */
  if (type == PUGL_MODULE) snprintf(name, sizeof name, "tessera-%p", (void *)&tessera_desktop);
  puglSetWorldString(v->world, PUGL_CLASS_NAME, name);
  v->view = puglNewView(v->world);
  if (v->view == NULL) {
    snprintf(error, TESSERA_ERROR, "the window system gives no view");
    return false;
  }
  puglSetHandle(v->view, handle);
#if defined(__APPLE__)
  puglSetBackend(v->view, tessera_metal_backend());
#else
  puglSetBackend(v->view, puglStubBackend());
#endif
  puglSetEventFunc(v->view, on_event);
  puglSetViewHint(v->view, PUGL_RESIZABLE, 1);
  double scale = v->host_scale > 0.0 ? v->host_scale : puglGetScaleFactor(v->view);
  v->scale = scale > 0.0 ? scale : 1.0;
  return true;
}

static bool open_gpu(tessera_view *v, tessera_windows *windows, bool paced, char *error) {
#if defined(_WIN32)
  WGPUSurfaceSourceWindowsHWND source = WGPU_SURFACE_SOURCE_WINDOWS_HWND_INIT;
  source.hinstance = GetModuleHandleW(NULL);
  source.hwnd = (void *)puglGetNativeView(v->view);
#elif defined(__APPLE__)
  WGPUSurfaceSourceMetalLayer source = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;
  source.layer = tessera_metal_layer(v->view);
#else
  WGPUSurfaceSourceXlibWindow source = WGPU_SURFACE_SOURCE_XLIB_WINDOW_INIT;
  source.display = puglGetNativeWorld(v->world);
  source.window = puglGetNativeView(v->view);
#endif
  v->gpu = tessera_gpu_new(windows, &source.chain, paced, error);
  if (v->gpu == NULL) return false;
  if (v->width > 0) tessera_gpu_resize(v->gpu, v->width, v->height);
  return true;
}

PuglSpan tessera_view_span(const tessera_view *v, double size) {
  double pixels = round(size * v->scale);
  return (PuglSpan)(!(pixels >= 1.0) ? 1.0 : pixels > 8192.0 ? 8192.0 : pixels);
}

bool tessera_view_open(tessera_view *v, tessera_windows *windows, double width, double height, bool paced, char *error) {
  puglSetSizeHint(v->view, PUGL_DEFAULT_SIZE, tessera_view_span(v, width), tessera_view_span(v, height));
  PuglStatus status = puglRealize(v->view);
  if (status != PUGL_SUCCESS) {
    snprintf(error, TESSERA_ERROR, "the window cannot open: %s", puglStrerror(status));
    return false;
  }
  return open_gpu(v, windows, paced, error);
}

void tessera_view_close(tessera_view *v) {
  tessera_gpu_free(v->gpu);
  if (v->view != NULL) puglFreeView(v->view);
  if (v->world != NULL) puglFreeWorld(v->world);
  free(v->events);
  *v = (tessera_view){.scale = 1.0, .host_scale = v->host_scale};
}

zane_bytes tessera_reason(const char *text) {
  zane_bytes out = {0, strlen(text)};
  if (out.size == 0) return out;
  uint8_t *bytes = zane_bytes_alloc(out.size);
  memcpy(bytes, text, out.size);
  out.data = bytes;
  return out;
}
