/* The desktop runner's window and its loop. */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#elif !defined(__APPLE__)
#  include <X11/Xlib.h>
#  include <poll.h>
#endif

#include <pugl/pugl.h>

#include "view.h"

/* The least time from one frame to the next, in seconds, for a display that
   makes no frame wait, as a virtual one. It is shorter than the period of
   common displays, whose own wait then paces consecutive frames. */
#define SHORTEST_FRAME (1.0 / 250.0)

/* The longest wait for an event, in seconds. A driver's thread that shares the
   connection to the window system may take an event from it while the loop
   waits, and the loop finds that event after the wait. */
#define LONGEST_WAIT 0.1

/* The longest wait while a file dialog is open or the clipboard has not taken a
   copied text, because neither sends an event when it is done
   (`tessera_view_is_waiting`), and the period of the resize timer. */
#define POLL_PERIOD (1.0 / 60.0)

/* The timer that draws while the window system holds the loop, as Windows
   and macOS do while the user resizes a window. */
enum { RESIZE_TIMER = 1 };

typedef struct {
  void *app;
  void (*on_frame)(void *app, zane_span events, double width, double height, double scale, double time);
  tessera_view view;
  /* When the last frame began, in seconds, and the time of the next frame when no
     event causes one before. */
  double began, due;
  bool closed, drew;
} window;

/* What the window shows, for the experiment `automatic-redraw`. One window runs at
   a time. */
static struct {
  tessera_quad *quads;
  size_t count, capacity;
  double width, height;
  /* Whether the window system lost the picture, and whether the last frame was drawn. */
  bool repaint, presented;
  double compared;
} shown;

double tessera_check(const tessera_windows *windows) {
  (void)windows;
  static double check = -1.0;
  if (check < 0.0) {
    const char *value = getenv("TESSERA_CHECK");
    check = value == NULL ? 0.0 : fmax(strtod(value, NULL), 0.0);
  }
  return check;
}

bool tessera_is_shown(tessera_windows *windows, zane_span quads) {
  tessera_view *v = windows->view;
  if (v == NULL) return false;
  double began = puglGetTime(v->world);
  bool same = shown.quads != NULL && !shown.repaint && isinf(tessera_gpu_retry(v->gpu)) && shown.width == v->width &&
              shown.height == v->height && shown.count == quads.count &&
              memcmp(shown.quads, quads.data, quads.count * sizeof(tessera_quad)) == 0;
  if (!same) {
    if (quads.count >= shown.capacity) {
      shown.capacity = quads.count * 2 + 1;
      shown.quads = realloc(shown.quads, shown.capacity * sizeof(tessera_quad));
      if (shown.quads == NULL) abort();
    }
    if (quads.count > 0) memcpy(shown.quads, quads.data, quads.count * sizeof(tessera_quad));
    shown.count = quads.count;
    shown.width = v->width;
    shown.height = v->height;
    shown.repaint = false;
  }
  shown.presented = !same;
  shown.compared = puglGetTime(v->world) - began;
  return same;
}

/* When the next frame may be drawn: at once after an event, or at the time that
   the app requested, but not too soon after the last frame. */
static double next_frame(const window *w) {
  return fmax(w->view.event_count > 0 ? 0.0 : w->due, w->began + SHORTEST_FRAME);
}

static bool is_due(const window *w) { return next_frame(w) <= puglGetTime(w->view.world); }

static void frame(window *w) {
  tessera_view *v = &w->view;
  if (v->gpu == NULL || v->width == 0 || w->closed) return;
  zane_span span = {v->events, v->event_count};
  /* `on_frame` runs no event loop, so no event arrives until it returns. */
  v->event_count = 0;
  w->began = puglGetTime(v->world);
  v->wake = INFINITY;
  w->on_frame(w->app, span, v->width / v->scale, v->height / v->scale, v->scale, w->began);
  w->drew = true;
  /* When the window does not show this frame, the time of the next frame depends
     on the GPU and not on the app: a hidden window would otherwise run its
     animations without a pause. */
  double retry = tessera_gpu_retry(v->gpu);
  w->due = w->began + (isinf(retry) ? v->wake : retry);
  if (tessera_gpu_error(v->gpu) != NULL) w->closed = true;
  /* One line for each frame: when it began, its seconds, the seconds of the
     comparison, whether it reached the GPU, its events, and the left edge of
     the last quad. */
  if (getenv("TESSERA_STATS") != NULL) {
    bool automatic = tessera_check(NULL) > 0.0;
    double x = automatic && shown.count > 0 ? shown.quads[shown.count - 1].x0 : 0.0;
    fprintf(stderr, "frame %.6f %.6f %.9f %d %zu %.3f\n", w->began, puglGetTime(v->world) - w->began,
            automatic ? shown.compared : 0.0, !automatic || shown.presented, span.count, x);
  }
}

static PuglStatus on_event(PuglView *view, const PuglEvent *event) {
  window *w = puglGetHandle(view);
  switch (event->type) {
    case PUGL_UPDATE:
      if (!is_due(w)) break;
      /* An automatic frame may leave the window as it is, so a `PUGL_EXPOSE` has
         to come from the window system alone. */
      if (tessera_check(NULL) == 0.0)
        puglObscureView(view);
      else if (puglGetVisible(view))
        frame(w);
      break;
    case PUGL_EXPOSE:
      shown.repaint = true;
      frame(w);
      break;
    case PUGL_LOOP_ENTER:
      puglStartTimer(view, RESIZE_TIMER, POLL_PERIOD);
      break;
    case PUGL_LOOP_LEAVE:
      puglStopTimer(view, RESIZE_TIMER);
      break;
    case PUGL_TIMER:
      if (event->timer.id != RESIZE_TIMER) break;
      tessera_view_poll(&w->view);
      if (is_due(w)) frame(w);
      break;
    case PUGL_CLOSE:
      w->closed = true;
      break;
    default:
      if (tessera_view_event(&w->view, event)) w->due = 0.0;
      break;
  }
  return PUGL_SUCCESS;
}

/* Waits until an event arrives, but no longer than `seconds`. On X11 and Windows
   `puglUpdate` would wait to the end also when an event arrives. */
static void wait_for_event(tessera_view *v, double seconds) {
#if defined(__APPLE__)
  puglUpdate(v->world, fmin(seconds, POLL_PERIOD));
#else
  int milliseconds = (int)ceil(seconds * 1e3);
#  if defined(_WIN32)
  (void)v;
  MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)milliseconds, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
#  else
  Display *display = puglGetNativeWorld(v->world);
  /* `XPending` also sends the requests that Xlib holds back. */
  if (XPending(display) > 0) return;
  struct pollfd connection = {.fd = ConnectionNumber(display), .events = POLLIN};
  poll(&connection, 1, milliseconds);
#  endif
#endif
}

/* Opens the window and runs it until the user closes it. Writes why it
   could not to `error`, which stays empty on success. */
static void run(window *w, tessera_windows *windows, const char *title, double width, double height, char *error) {
  tessera_view *v = &w->view;
  if (!tessera_view_connect(v, PUGL_PROGRAM, w, on_event, error)) return;
  puglSetViewString(v->view, PUGL_WINDOW_TITLE, title);
  if (!tessera_view_open(v, windows, width, height, true, error)) return;
  windows->window = v->gpu;
  windows->view = v;
  puglShow(v->view, PUGL_SHOW_RAISE);
  /* Whether a frame was due and pugl sent no `PUGL_EXPOSE`, as while the window is
     hidden. An event ends that. */
  bool stalled = false;
  while (!w->closed) {
    tessera_view_poll(v);
    double longest = tessera_view_is_waiting(v) ? POLL_PERIOD : LONGEST_WAIT;
    double left = stalled ? longest : fmin(next_frame(w) - puglGetTime(v->world), longest);
    w->drew = false;
    if (left > 0.0) wait_for_event(v, left);
    bool due = is_due(w);
    puglUpdate(v->world, 0.0);
    stalled = due && !w->drew;
  }
  windows->window = NULL;
  windows->view = NULL;
  const char *reported = tessera_gpu_error(v->gpu);
  if (reported != NULL) snprintf(error, TESSERA_ERROR, "%s", reported);
}

zane_bytes tessera_run(void *app, zane_bytes title, double width, double height,
                       void (*on_frame)(void *app, zane_span events, double width, double height, double scale, double time)) {
  char error[TESSERA_ERROR] = {0};
  window w = {.app = app, .on_frame = on_frame, .view.scale = 1.0};
  char *name = calloc(title.size + 1, 1);
  if (name == NULL) abort();
  if (title.size > 0) memcpy(name, title.data, title.size);
  if (tessera_desktop.window != NULL)
    snprintf(error, sizeof error, "a window is running already");
  else
    run(&w, &tessera_desktop, name, width, height, error);
  tessera_view_close(&w.view);
  free(name);
  return tessera_reason(error);
}

zane_bytes tessera_pasted(tessera_windows *windows) { return windows->view != NULL ? tessera_view_pasted(windows->view) : tessera_reason(""); }
zane_bytes tessera_dropped(tessera_windows *windows) { return windows->view != NULL ? tessera_view_dropped(windows->view) : tessera_reason(""); }

zane_bytes tessera_picked(tessera_windows *windows) { return windows->view != NULL ? tessera_view_picked(windows->view) : tessera_reason(""); }

void tessera_ask(tessera_windows *windows, int32_t action, zane_bytes title, zane_bytes name, zane_bytes folder, zane_bytes filters) {
  if (windows->view != NULL) tessera_view_ask(windows->view, action, title, name, folder, filters);
}

void tessera_respond(tessera_windows *windows, int32_t cursor, bool copied, zane_bytes text, bool paste, double wake) {
  if (windows->view == NULL) return;
  windows->view->wake = wake;
  tessera_view_respond(windows->view, cursor, copied, text, paste);
}
