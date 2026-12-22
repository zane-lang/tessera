/* The desktop runner's window: pugl opens it and reports its events, and the
   GPU renderer draws into it. */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pugl/pugl.h>
#include <pugl/stub.h>

#include "gpu.h"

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

/* The loop's pace in seconds while the window draws nothing, as when it is
   hidden. */
#define FRAME_PERIOD (1.0 / 60.0)

/* The least time from one frame to the next, in seconds, for a display that
   makes no frame wait, as a virtual one. It is shorter than the period of
   common displays, whose own wait then paces the loop. */
#define SHORTEST_FRAME (1.0 / 250.0)

/* `puglUpdate` returns at once for a shorter wait than this, in seconds. On
   Windows it also returns this much before the end of a longer one. */
#define SHORTEST_WAIT 0.002
#if defined(_WIN32)
#  define EARLY_RETURN SHORTEST_WAIT
#else
#  define EARLY_RETURN 0.0
#endif

/* The timer that draws while the window system holds the loop, as Windows
   and macOS do while the user resizes a window. */
enum { RESIZE_TIMER = 1 };

/* `kind` of `tessera_event`. */
enum { MOTION = 1, PRESS, RELEASE, WHEEL, KEY_DOWN, KEY_UP, TEXT };

typedef struct {
  void *app;
  void (*on_frame)(void *app, zane_span events, double width, double height, double scale, double time);
  PuglWorld *world;
  PuglView *view;
  tessera_gpu *gpu;
  tessera_event *events;
  size_t event_count, event_capacity;
  uint32_t width, height;
  double scale;
  /* When the last frame began, in seconds. */
  double began;
  bool closed, drew;
} window;

static void add_event(window *w, int32_t kind, int32_t code, double x, double y) {
  if (w->event_count == w->event_capacity) {
    w->event_capacity = w->event_capacity * 2 + 64;
    tessera_event *grown = realloc(w->events, w->event_capacity * sizeof *grown);
    if (grown == NULL) abort();
    w->events = grown;
  }
  w->events[w->event_count++] = (tessera_event){kind, code, x, y};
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

static void frame(window *w) {
  if (w->gpu == NULL || w->width == 0 || w->closed) return;
  tessera_event *events = w->events;
  zane_span span = {events, w->event_count};
  /* `on_frame` runs no event loop, so no event arrives until it returns. */
  w->event_count = 0;
  w->began = puglGetTime(w->world);
  w->on_frame(w->app, span, w->width / w->scale, w->height / w->scale, w->scale, w->began);
  w->drew = true;
  if (tessera_gpu_error(w->gpu) != NULL) w->closed = true;
}

static PuglStatus on_event(PuglView *view, const PuglEvent *event) {
  window *w = puglGetHandle(view);
  switch (event->type) {
    case PUGL_CONFIGURE:
      w->scale = event->configure.scale > 0.0 ? event->configure.scale : 1.0;
      if (w->gpu != NULL && (event->configure.width != w->width || event->configure.height != w->height))
        tessera_gpu_resize(w->gpu, event->configure.width, event->configure.height);
      w->width = event->configure.width;
      w->height = event->configure.height;
      break;
    case PUGL_UPDATE:
      puglObscureView(view);
      break;
    case PUGL_EXPOSE:
      frame(w);
      break;
    case PUGL_LOOP_ENTER:
      puglStartTimer(view, RESIZE_TIMER, FRAME_PERIOD);
      break;
    case PUGL_LOOP_LEAVE:
      puglStopTimer(view, RESIZE_TIMER);
      break;
    case PUGL_TIMER:
      if (event->timer.id == RESIZE_TIMER) frame(w);
      break;
    case PUGL_CLOSE:
      w->closed = true;
      break;
    case PUGL_MOTION:
      add_event(w, MOTION, 0, event->motion.x / w->scale, event->motion.y / w->scale);
      break;
    case PUGL_BUTTON_PRESS:
    case PUGL_BUTTON_RELEASE:
      if (event->type == PUGL_BUTTON_PRESS) puglGrabFocus(view);
      if (button_number(event->button.button) != 0)
        add_event(w, event->type == PUGL_BUTTON_PRESS ? PRESS : RELEASE, button_number(event->button.button), event->button.x / w->scale,
                  event->button.y / w->scale);
      break;
    case PUGL_SCROLL:
      /* pugl counts up as positive, and `Event.wheel` down. */
      add_event(w, WHEEL, 0, event->scroll.dx * LINE_HEIGHT, -event->scroll.dy * LINE_HEIGHT);
      break;
    case PUGL_KEY_PRESS:
    case PUGL_KEY_RELEASE:
      if (event->key.key != 0) add_event(w, event->type == PUGL_KEY_PRESS ? KEY_DOWN : KEY_UP, key_code(event->key.key), 0, 0);
      break;
    case PUGL_TEXT:
      /* Enter, Backspace and other control characters are keys, not text. */
      if (event->text.character >= 32 && event->text.character != 127) add_event(w, TEXT, (int32_t)event->text.character, 0, 0);
      break;
    default:
      break;
  }
  return PUGL_SUCCESS;
}

static bool open_gpu(window *w, tessera_windows *windows, char *error) {
#if defined(_WIN32)
  WGPUSurfaceSourceWindowsHWND source = WGPU_SURFACE_SOURCE_WINDOWS_HWND_INIT;
  source.hinstance = GetModuleHandleW(NULL);
  source.hwnd = (void *)puglGetNativeView(w->view);
#elif defined(__APPLE__)
  WGPUSurfaceSourceMetalLayer source = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;
  source.layer = tessera_metal_layer(w->view);
#else
  WGPUSurfaceSourceXlibWindow source = WGPU_SURFACE_SOURCE_XLIB_WINDOW_INIT;
  source.display = puglGetNativeWorld(w->world);
  source.window = puglGetNativeView(w->view);
#endif
  w->gpu = tessera_gpu_new(windows, &source.chain, error);
  if (w->gpu == NULL) return false;
  if (w->width > 0) tessera_gpu_resize(w->gpu, w->width, w->height);
  return true;
}

static PuglSpan span_of(double size) { return (PuglSpan)(size < 1.0 ? 1.0 : size > 8192.0 ? 8192.0 : size); }

/* Opens the window and runs it until the user closes it. Writes why it
   could not to `error`, which stays empty on success. */
static void run(window *w, tessera_windows *windows, const char *title, double width, double height, char *error) {
  w->world = puglNewWorld(PUGL_PROGRAM, 0);
  if (w->world == NULL) {
    snprintf(error, TESSERA_ERROR, "the window system gives no windows; on Linux the runner needs an X11 display");
    return;
  }
  puglSetWorldString(w->world, PUGL_CLASS_NAME, "tessera");
  w->view = puglNewView(w->world);
  puglSetHandle(w->view, w);
#if defined(__APPLE__)
  puglSetBackend(w->view, tessera_metal_backend());
#else
  puglSetBackend(w->view, puglStubBackend());
#endif
  puglSetEventFunc(w->view, on_event);
  puglSetViewString(w->view, PUGL_WINDOW_TITLE, title);
  puglSetViewHint(w->view, PUGL_RESIZABLE, 1);
  double scale = puglGetScaleFactor(w->view);
  if (!(scale > 0.0)) scale = 1.0;
  puglSetSizeHint(w->view, PUGL_DEFAULT_SIZE, span_of(width * scale), span_of(height * scale));
  PuglStatus status = puglRealize(w->view);
  if (status != PUGL_SUCCESS) {
    snprintf(error, TESSERA_ERROR, "the window cannot open: %s", puglStrerror(status));
    return;
  }
  if (!open_gpu(w, windows, error)) return;
  windows->window = w->gpu;
  puglShow(w->view, PUGL_SHOW_RAISE);
  /* Each update draws one frame, which waits for the display when it
     presents. `wait` paces the loop where nothing else does. */
  double wait = 0.0;
  while (!w->closed) {
    w->drew = false;
    puglUpdate(w->world, wait);
    double left = w->began + SHORTEST_FRAME - puglGetTime(w->world);
    wait = !w->drew ? FRAME_PERIOD : left > 0.0 ? fmax(left, SHORTEST_WAIT) + EARLY_RETURN : 0.0;
  }
  windows->window = NULL;
  const char *reported = tessera_gpu_error(w->gpu);
  if (reported != NULL) snprintf(error, TESSERA_ERROR, "%s", reported);
}

zane_bytes tessera_run(void *app, zane_bytes title, double width, double height,
                       void (*on_frame)(void *app, zane_span events, double width, double height, double scale, double time)) {
  char error[TESSERA_ERROR] = {0};
  window w = {.app = app, .on_frame = on_frame, .scale = 1.0};
  char *name = calloc(title.size + 1, 1);
  if (name == NULL) abort();
  if (title.size > 0) memcpy(name, title.data, title.size);
  if (tessera_desktop.window != NULL)
    snprintf(error, sizeof error, "a window is running already");
  else
    run(&w, &tessera_desktop, name, width, height, error);
  tessera_gpu_free(w.gpu);
  if (w.view != NULL) puglFreeView(w.view);
  if (w.world != NULL) puglFreeWorld(w.world);
  free(w.events);
  free(name);
  zane_bytes out = {0, strlen(error)};
  if (out.size == 0) return out;
  uint8_t *bytes = zane_bytes_alloc(out.size);
  memcpy(bytes, error, out.size);
  out.data = bytes;
  return out;
}
