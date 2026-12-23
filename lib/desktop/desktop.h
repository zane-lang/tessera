#include <stdbool.h>

#include <zane_ffi.h>

/* The window system and the GPU, and the tables of images and fonts that the
   program loaded for its windows. */
typedef struct tessera_windows tessera_windows;
extern tessera_windows tessera_desktop;

/* One primitive in physical pixels, laid out as the shader's instance.
   `shape`, `style` and the numbers follow `Primitive` in
   drawn.zn of the package `gui`. */
typedef struct tessera_quad {
  float x0, y0, x1, y1;
  float r0, r1, r2, r3;
  float gx0, gy0, gx1, gy1;
  float cx0, cy0, cx1, cy1;
  float first_red, first_green, first_blue, first_alpha;
  float last_red, last_green, last_blue, last_alpha;
  float stroke, blur, gr;
  int32_t shape, style, image, font, glyph;
} tessera_quad;

/* One event of the window. Positions and distances are logical pixels.
   `kind` is 1 for a motion to (x, y), 2 for a press and 3 for a release of
   the button `code` at (x, y), 4 for scrolling by (x, y), 5 for the key
   `code` going down and 6 for its going up, 7 for the typed character `code`,
   8 for the clipboard's text, which `tessera_pasted` returns, 9 for a change
   of the modifier keys, 10 for files dropped at (x, y), whose URIs
   `tessera_dropped` returns, and 11 for the answer of a file dialog, which
   `tessera_picked` returns; its `code` is 1 when the system showed no dialog.
   `modifiers` holds the keys the user holds after
   the event: 1 for Shift, 2 for Control, 4 for Alt, 8 for Command or the
   Windows key, and 16 for the key of shortcuts. `count` is the number of
   clicks in a row, for a press or a release. */
typedef struct tessera_event {
  int32_t kind, code, modifiers, count;
  double x, y;
} tessera_event;

/* Adds an image of `width` by `height` pixels, four bytes each, to the table,
   and returns its number, or 0 when it is empty, its sides exceed 8192
   pixels, or `rgba` is too short. */
int32_t tessera_load_image(tessera_windows *windows, int32_t width, int32_t height, zane_bytes rgba);

/* Adds the font file `file` to the table and returns its number. The shipped
   font is number 1. */
int32_t tessera_load_font(tessera_windows *windows, zane_bytes file);

/* Opens a window of `width` by `height` logical pixels and calls `on_frame`
   for each frame: after events, after a change of the window, and at the time that
   the last frame set (`tessera_respond`). It passes `app`, the frame's events,
   the window's size in logical pixels, its physical pixels per logical pixel and
   the time in seconds. It returns when the user closes the window. `on_frame`
   draws through `tessera_present`, unless `tessera_is_shown` returns true. The
   result is empty, or why the window could not be opened or drawn. */
zane_bytes tessera_run(void *app, zane_bytes title, double width, double height,
                       void (*on_frame)(void *app, zane_span events, double width, double height, double scale, double time));

/* The text of an event of kind 8 in the running window. Each call takes the text
   of the next such event. */
zane_bytes tessera_pasted(tessera_windows *windows);

/* The URIs of an event of kind 10 in the running window, one per line. Each call
   takes those of the next such event. */
zane_bytes tessera_dropped(tessera_windows *windows);

/* The answer of the last event of kind 11 in the running window: the URIs of the
   picked files, one per line, or the reason why the system showed no dialog. */
zane_bytes tessera_picked(tessera_windows *windows);

/* Opens the system's file dialog over the running window. `action` is a number of
   `FileAction`, `folder` is a path, and `filters` holds one line for each type
   of file: its name, and then each ending after a tab. */
void tessera_ask(tessera_windows *windows, int32_t action, zane_bytes title, zane_bytes name, zane_bytes folder, zane_bytes filters);

/* Answers the requests that a frame made of the running window: the
   pointer's shape, a number of `Cursor`; `text` for the clipboard when
   `copied`; and the clipboard's text, as a later event, when `paste`. The next
   frame begins after `wake` seconds, or sooner when an event arrives. */
void tessera_respond(tessera_windows *windows, int32_t cursor, bool copied, zane_bytes text, bool paste, double wake);

/* Returns true when the running window shows `quads` already, so the frame has
   nothing to draw. Otherwise it keeps a copy of `quads`, which the frame then
   draws. */
bool tessera_is_shown(tessera_windows *windows, zane_span quads);

/* A view inside a window that a host owns. The host runs the event loop, and
   all of these functions run on the thread that runs the host's windows. Only
   `tessera_embedded_open` waits, until the GPU is ready. Sizes are logical pixels. */
typedef struct tessera_embedded tessera_embedded;

/* The view's size, and how many events arrived since the last update. */
typedef struct tessera_collected {
  double width, height;
  int32_t events;
} tessera_collected;

/* Makes a view that is not open yet. */
tessera_embedded *tessera_embedded_new(tessera_windows *windows);
void tessera_embedded_free(tessera_embedded *view);

/* Opens the view inside `parent`, the host's native window: an `HWND`, an
   `NSView *` or an X11 window's number. The result is empty, or why the view
   could not open. */
zane_bytes tessera_embedded_open(tessera_embedded *view, int64_t parent, double width, double height);

/* Closes the view, which may open again. */
void tessera_embedded_close(tessera_embedded *view);

/* Returns true while the view is open. A view whose parent window is gone
   closes at the next `tessera_embedded_update`. */
bool tessera_embedded_is_open(tessera_embedded *view);

/* The physical pixels per logical pixel: the scale the host set, or the
   window system's. */
double tessera_embedded_scale(tessera_embedded *view);
void tessera_embedded_set_scale(tessera_embedded *view, double scale);

void tessera_embedded_resize(tessera_embedded *view, double width, double height);
void tessera_embedded_set_hidden(tessera_embedded *view, bool hidden);

/* Collects the events that arrived, for as many calls of
   `tessera_embedded_event`. */
tessera_collected tessera_embedded_update(tessera_embedded *view);

/* The next event collected. */
tessera_event tessera_embedded_event(tessera_embedded *view);

/* Returns true when the view needs a frame: when the time that the last frame set
   for the next frame is `reached`, when the view has an event that `tessera_embedded_event` has not
   returned, or when it does not show the last frame at its size. Returns false
   while the view is closed or hidden. */
bool tessera_embedded_is_due(tessera_embedded *view, bool reached);

/* `tessera_pasted`, `tessera_dropped`, `tessera_picked`, `tessera_ask` and
   `tessera_respond` for an embedded view, whose host keeps the time of the next
   frame. */
zane_bytes tessera_embedded_pasted(tessera_embedded *view);
zane_bytes tessera_embedded_dropped(tessera_embedded *view);
zane_bytes tessera_embedded_picked(tessera_embedded *view);
void tessera_embedded_ask(tessera_embedded *view, int32_t action, zane_bytes title, zane_bytes name, zane_bytes folder, zane_bytes filters);
void tessera_embedded_respond(tessera_embedded *view, int32_t cursor, bool copied, zane_bytes text, bool paste);

/* `tessera_embedded_begin` makes `tessera_present` draw into the view until
   `tessera_embedded_end`, and returns false, with nothing to end, when the
   view shows nothing. The result of `tessera_embedded_end` is empty, or why
   the GPU failed. */
bool tessera_embedded_begin(tessera_embedded *view);

/* `tessera_is_shown` for an embedded view. Each view keeps its own copy. */
bool tessera_embedded_is_shown(tessera_embedded *view, zane_span quads);

zane_bytes tessera_embedded_end(tessera_embedded *view);

/* A renderer keeps the glyphs it draws in an atlas. In each of these three
   functions, `offscreen` picks the renderer for images, and false the renderer
   of the window whose frame is running, and `quads` is a list of `tessera_quad`s.

   The verbs with `offscreen` use the renderer for images when it is true, and
   the window's otherwise. `tessera_offscreen` makes the renderer for images
   when there is none, and returns whether there is one.
   `tessera_missing` returns the number, counted from 1, of the first quad
   after the first `after` ones whose glyph the atlas lacks, or 0 when there
   is none. `tessera_place` adds the glyph of quad number `index`, from the
   bytes of `glyphCoverage` in font.zn, and returns false when the atlas is
   full. `tessera_forget` empties the atlas. */
bool tessera_offscreen(tessera_windows *windows);
int32_t tessera_missing(tessera_windows *windows, zane_span quads, int32_t after, bool offscreen);
bool tessera_place(tessera_windows *windows, zane_span quads, int32_t index, zane_bytes coverage, bool offscreen);
void tessera_forget(tessera_windows *windows, bool offscreen);

/* The file of font `number`, or an empty view for the shipped font and for a
   number the table lacks. */
zane_bytes tessera_font_file(const tessera_windows *windows, int32_t number);

/* Draws the list of `tessera_quad`s into the window whose frame is running. The
   caller first passes the same list to `tessera_is_shown`, or to
   `tessera_embedded_is_shown` for a view, because only these two record what the
   window shows. */
void tessera_present(tessera_windows *windows, zane_span quads);

/* Draws the list of `tessera_quad`s on the GPU into a transparent image of
   `width` by `height` pixels, and returns four bytes per pixel, with
   straight alpha. The result is empty when the GPU could not draw, and
   `tessera_failure` then returns the reason. */
zane_bytes tessera_render(tessera_windows *windows, zane_span quads, int32_t width, int32_t height);

/* Why the last `tessera_offscreen` made no renderer, or the last
   `tessera_render` drew nothing. */
zane_bytes tessera_failure(const tessera_windows *windows);
