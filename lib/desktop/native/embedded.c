/* A view inside a window that a host owns, such as a plugin's editor. The
   host owns the event loop too, so the functions here return at once, and
   the program calls them from the host's timer. Opening a view waits until the
   GPU is ready, and a frame waits for the display where the GPU offers no
   other way (gpu.c). */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pugl/pugl.h>

#include "view.h"

#if defined(__APPLE__)
#  include <objc/message.h>
#  include <objc/runtime.h>
#elif defined(_WIN32)
#  include <windows.h>
#else
#  include <X11/Xlib.h>
#endif

struct tessera_embedded {
  tessera_windows *windows;
  tessera_view view;
  /* The first event that `tessera_embedded_event` has not returned. */
  size_t next_event;
  /* The size the program asked for, in logical pixels. */
  double width, height;
  bool hidden;
  /* Whether pugl still has to report the size after a change. */
  bool unreported;
  /* Whether the window system shows no frame of the view's current size. */
  bool stale;
  /* The time on pugl's clock until which the GPU has no surface to draw into
     (`tessera_gpu_retry`). */
  double retry_at;
  /* `windows->window` before this frame. */
  tessera_gpu *outer;
};

/* A host may destroy its window before it closes the view. X11 destroys the
   view's window with it, and pugl still sends requests for that window
   when it handles older events. Xlib's default error handler ends the process on the
   error that follows. Between `guard` and `unguard`, errors on the view's own
   connection are ignored, and others go to the handler of the host. */
#if defined(__APPLE__) || defined(_WIN32)
static void guard(tessera_embedded *e) { (void)e; }
static void unguard(void) {}
#else
static Display *guarded;
static XErrorHandler host_handler;

static int on_x_error(Display *display, XErrorEvent *error) {
  return display == guarded || host_handler == NULL ? 0 : host_handler(display, error);
}

static void guard(tessera_embedded *e) {
  guarded = e->view.world != NULL ? puglGetNativeWorld(e->view.world) : NULL;
  host_handler = XSetErrorHandler(on_x_error);
}

static void unguard(void) {
  XErrorHandler last = XSetErrorHandler(host_handler);
  /* Another thread of the host may have set a handler meanwhile. */
  if (last != on_x_error) XSetErrorHandler(last);
  guarded = NULL;
}
#endif

static PuglStatus on_event(PuglView *view, const PuglEvent *event) {
  tessera_embedded *e = puglGetHandle(view);
  if (event->type == PUGL_CONFIGURE) e->unreported = false;
  if (tessera_view_event(&e->view, event) || event->type == PUGL_EXPOSE) {
    e->stale = true;
    e->retry_at = 0.0;
  }
  return PUGL_SUCCESS;
}

static bool is_open(const tessera_embedded *e) { return e->view.gpu != NULL; }

/* Whether the window system has destroyed the view, as it does when the host
   destroys the parent window. Pugl notices only on X11. */
static bool is_orphan(const tessera_embedded *e) {
  PuglNativeView native = puglGetNativeView(e->view.view);
#if defined(__APPLE__)
  /* Pugl holds on to the view, and a parent lets go of it at its end. */
  return ((id (*)(id, SEL))objc_msgSend)((id)native, sel_registerName("superview")) == NULL;
#elif defined(_WIN32)
  return !IsWindow((HWND)native);
#else
  return native == 0;
#endif
}

/* Whether the host's window `parent` exists. A surface in one that does not
   would end the process. */
static bool has_parent(const tessera_embedded *e, int64_t parent) {
#if defined(__APPLE__)
  (void)e;
  return parent != 0;
#elif defined(_WIN32)
  (void)e;
  return IsWindow((HWND)parent);
#else
  XWindowAttributes attributes;
  return parent != 0 && XGetWindowAttributes(puglGetNativeWorld(e->view.world), (Window)parent, &attributes);
#endif
}

static bool make_view(tessera_embedded *e, char *error) {
  if (e->view.view != NULL) return true;
  bool made = tessera_view_connect(&e->view, PUGL_MODULE, e, on_event, error);
  if (!made) tessera_view_close(&e->view);
  return made;
}

static void show(tessera_embedded *e) {
#if defined(__APPLE__)
  /* pugl shows and hides only a window of its own on macOS. */
  ((void (*)(id, SEL, BOOL))objc_msgSend)((id)puglGetNativeView(e->view.view), sel_registerName("setHidden:"), e->hidden ? YES : NO);
#else
  if (e->hidden)
    puglHide(e->view.view);
  else
    puglShow(e->view.view, PUGL_SHOW_PASSIVE);
#endif
}

static void set_size(tessera_embedded *e) {
  e->unreported = true;
  puglSetSizeHint(e->view.view, PUGL_CURRENT_SIZE, tessera_view_span(&e->view, e->width), tessera_view_span(&e->view, e->height));
}

static void resize(tessera_embedded *e) {
  if (!is_open(e)) return;
  guard(e);
  set_size(e);
  unguard();
}

tessera_embedded *tessera_embedded_new(tessera_windows *windows) {
  tessera_embedded *e = calloc(1, sizeof *e);
  if (e == NULL) abort();
  e->windows = windows;
  e->view.scale = 1.0;
  return e;
}

bool tessera_embedded_is_open(tessera_embedded *e) { return is_open(e); }

void tessera_embedded_close(tessera_embedded *e) {
  guard(e);
  tessera_view_close(&e->view);
  unguard();
  e->next_event = 0;
}

void tessera_embedded_free(tessera_embedded *e) {
  tessera_embedded_close(e);
  free(e);
}

zane_bytes tessera_embedded_open(tessera_embedded *e, int64_t parent, double width, double height) {
  char error[TESSERA_ERROR] = {0};
  if (is_open(e)) return tessera_reason("the view is open already");
  e->width = width;
  e->height = height;
  if (!make_view(e, error)) return tessera_reason(error);
  guard(e);
  puglSetParent(e->view.view, (PuglNativeView)parent);
  if (!has_parent(e, parent)) {
    snprintf(error, sizeof error, "the host's window does not exist");
    tessera_view_close(&e->view);
  } else if (tessera_view_open(&e->view, e->windows, width, height, false, error)) {
    set_size(e);
    e->stale = true;
    e->retry_at = 0.0;
    e->hidden = false;
    show(e);
  } else {
    tessera_view_close(&e->view);
  }
  unguard();
  return tessera_reason(error);
}

double tessera_embedded_scale(tessera_embedded *e) {
  char error[TESSERA_ERROR];
  make_view(e, error);
  return e->view.scale;
}

void tessera_embedded_set_scale(tessera_embedded *e, double scale) {
  if (!(scale > 0.0) || !isfinite(scale)) return;
  e->view.host_scale = e->view.scale = scale;
  resize(e);
}

void tessera_embedded_resize(tessera_embedded *e, double width, double height) {
  e->width = width;
  e->height = height;
  resize(e);
}

void tessera_embedded_set_hidden(tessera_embedded *e, bool hidden) {
  e->hidden = hidden;
  if (!hidden) e->stale = true;
  if (!is_open(e)) return;
  guard(e);
  show(e);
#if !defined(__APPLE__) && !defined(_WIN32)
  /* Xlib buffers the request, and a program may stop its frames for as long
     as the view is hidden. */
  XFlush(puglGetNativeWorld(e->view.world));
#endif
  unguard();
}

/* Handles what the window system sent since the last call. */
static void collect(tessera_embedded *e) {
  tessera_view *v = &e->view;
  if (!is_open(e)) return;
#if defined(__APPLE__)
  /* On macOS pugl reports a new size or scale when the view redraws. */
  if (e->unreported || (v->host_scale == 0.0 && puglGetScaleFactor(v->view) != v->scale)) puglObscureView(v->view);
#endif
  guard(e);
  puglUpdate(v->world, 0.0);
  unguard();
  if (is_orphan(e))
    tessera_embedded_close(e);
  else
    tessera_view_poll(v);
}

bool tessera_embedded_is_due(tessera_embedded *e, bool asked) {
  collect(e);
  if (!is_open(e) || e->hidden) return false;
  if (e->view.event_count > e->next_event) return true;
  return (asked || e->stale) && puglGetTime(e->view.world) >= e->retry_at;
}

tessera_collected tessera_embedded_update(tessera_embedded *e) {
  tessera_view *v = &e->view;
  /* Events also arrive between two updates, where the host's loop hands them
     to the view, as on Windows and macOS. Only those the program took go. */
  v->event_count -= e->next_event;
  if (e->next_event > 0 && v->event_count > 0) memmove(v->events, v->events + e->next_event, v->event_count * sizeof *v->events);
  e->next_event = 0;
  collect(e);
  if (!is_open(e)) return (tessera_collected){e->width, e->height, 0};
  /* Before the window system's first report. */
  if (v->width == 0 || v->height == 0) return (tessera_collected){e->width, e->height, (int32_t)v->event_count};
  return (tessera_collected){v->width / v->scale, v->height / v->scale, (int32_t)v->event_count};
}

tessera_event tessera_embedded_event(tessera_embedded *e) {
  tessera_view *v = &e->view;
  return e->next_event < v->event_count ? v->events[e->next_event++] : (tessera_event){0};
}

zane_bytes tessera_embedded_pasted(tessera_embedded *e) { return tessera_view_pasted(&e->view); }
zane_bytes tessera_embedded_dropped(tessera_embedded *e) { return tessera_view_dropped(&e->view); }

zane_bytes tessera_embedded_picked(tessera_embedded *e) { return tessera_view_picked(&e->view); }

void tessera_embedded_ask(tessera_embedded *e, int32_t action, zane_bytes title, zane_bytes name, zane_bytes folder, zane_bytes filters) {
  if (!is_open(e)) return;
  guard(e);
  tessera_view_ask(&e->view, action, title, name, folder, filters);
  unguard();
}

void tessera_embedded_respond(tessera_embedded *e, int32_t cursor, bool copied, zane_bytes text, bool paste) {
  if (!is_open(e)) return;
  guard(e);
  tessera_view_respond(&e->view, cursor, copied, text, paste);
  unguard();
}

/* `present` draws into this view until `tessera_embedded_end`, so no other
   view of the same `tessera_windows` may begin before then. */
bool tessera_embedded_begin(tessera_embedded *e) {
  if (!is_open(e) || e->hidden || e->view.width == 0 || e->view.height == 0) return false;
  e->outer = e->windows->window;
  e->windows->window = e->view.gpu;
  return true;
}

zane_bytes tessera_embedded_end(tessera_embedded *e) {
  e->windows->window = e->outer;
  e->outer = NULL;
  double retry = tessera_gpu_retry(e->view.gpu);
  e->stale = !isinf(retry);
  e->retry_at = e->stale ? puglGetTime(e->view.world) + retry : 0.0;
  const char *error = tessera_gpu_error(e->view.gpu);
  return tessera_reason(error != NULL ? error : "");
}
