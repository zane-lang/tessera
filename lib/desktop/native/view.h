/* A view that pugl opens and the GPU renderer draws into: the window of the
   desktop runner, or a view embedded in a host's window. */
#ifndef TESSERA_VIEW_H
#define TESSERA_VIEW_H

#include <pugl/pugl.h>

#include "dialog.h"
#include "gpu.h"

/* Text that another program handed over. */
typedef struct tessera_received {
  char *bytes;
  size_t size;
  struct tessera_received *next;
} tessera_received;

typedef struct tessera_view {
  PuglWorld *world;
  PuglView *view;
  tessera_gpu *gpu;
  /* The events since the last frame. */
  tessera_event *events;
  size_t event_count, event_capacity;
  /* The size in physical pixels, 0 until pugl reports it. */
  uint32_t width, height;
  /* Physical pixels per logical pixel. */
  double scale;
  /* The scale the host set, or 0 for the window system's. */
  double host_scale;
  /* The modifier keys the user holds, as in `tessera_event`. */
  int32_t modifiers;
  /* The modifier keys that are down, a bit for each side of the keyboard. */
  uint32_t held;
  /* The last press: when, where, of which button, and the clicks so far. */
  double pressed_at, pressed_x, pressed_y;
  int32_t pressed_button, clicks;
  /* The clicks of the last press of each button, by its number. */
  int32_t pressed_clicks[4];
  /* A copied text that the window system has not taken yet, or NULL, and its
     size. */
  char *copied;
  size_t copied_size;
  /* The texts of the pastes and the URIs of the drops that Zane has not taken
     yet, in the order of their events. */
  tessera_received *pasted, *dropped;
  /* The open file dialog, or NULL, and the answer of the dialog before it. */
  tessera_dialog *dialog;
  tessera_answer picked;
  /* Where the user last dragged files, in physical pixels. */
  double drag_x, drag_y;
  /* The pointer's shape. */
  int32_t cursor;
  /* The quads of the last frame drawn (`tessera_view_shows`). */
  tessera_quad *shown;
  size_t shown_count, shown_capacity;
  /* Whether the window system may show another picture than `shown`, or a picture of
     another size, so the next frame has to draw. */
  bool stale;
  /* The seconds until the next frame, as the last frame of the desktop runner's
     window set them (`tessera_respond`). */
  double wake;
} tessera_view;

/* Connects to the window system and makes a view, not open yet, whose events
   go to `on_event` and whose handle is `handle`. Returns false with the
   reason in `error`, which has room for `TESSERA_ERROR` bytes. */
bool tessera_view_connect(tessera_view *v, PuglWorldType type, void *handle, PuglEventFunc on_event, char *error);

/* Opens the view of a connected `v` with a size in logical pixels, and its
   renderer. `paced` makes each frame wait for the display. Returns false with
   the reason in `error`. */
bool tessera_view_open(tessera_view *v, tessera_windows *windows, double width, double height, bool paced, char *error);

/* Handles the events that a window and an embedded view share: a new size,
   the pointer, wheel, key and text events, pasted text, dropped files, the
   loss of the focus and the loss of a part of the picture. Returns true when the
   view has to draw again: after that loss, or a change of the size or the scale. */
bool tessera_view_event(tessera_view *v, const PuglEvent *event);

/* Returns true when the view shows `quads` already. Otherwise it keeps a copy of
   them, which the caller then draws. The caller sets `stale` when that fails. */
bool tessera_view_shows(tessera_view *v, zane_span quads);

/* Takes the text of the oldest paste, and the URIs of the oldest drop, that Zane
   has not taken. Zane releases them. */
zane_bytes tessera_view_pasted(tessera_view *v);
zane_bytes tessera_view_dropped(tessera_view *v);

/* Opens a file dialog (`tessera_ask`). A question while a dialog is open does
   nothing. */
void tessera_view_ask(tessera_view *v, int32_t action, zane_bytes title, zane_bytes name, zane_bytes folder, zane_bytes filters);

/* Adds an event when the file dialog has its answer, and offers a copied text to
   the window system again. The window's loop and each update of an embedded view
   call it. */
void tessera_view_poll(tessera_view *v);

/* Whether `tessera_view_poll` still waits for a dialog's answer or for the
   clipboard, neither of which sends an event. */
bool tessera_view_is_waiting(const tessera_view *v);

/* The answer of the last file dialog, which Zane releases. */
zane_bytes tessera_view_picked(const tessera_view *v);

/* Answers the requests of a frame (`tessera_respond`). */
void tessera_view_respond(tessera_view *v, int32_t cursor, bool copied, zane_bytes text, bool paste);

/* Closes the view and releases what it holds. */
void tessera_view_close(tessera_view *v);

/* A side of `size` logical pixels as pugl takes it, in physical pixels. */
PuglSpan tessera_view_span(const tessera_view *v, double size);

/* A copy of `text`, which Zane releases. */
zane_bytes tessera_reason(const char *text);

#endif
