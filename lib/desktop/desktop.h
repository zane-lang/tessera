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
   `code` going down and 6 for its going up, and 7 for the typed character
   `code`. */
typedef struct tessera_event {
  int32_t kind, code;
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
   once per frame with `app`, the frame's events, the window's size in
   logical pixels, its physical pixels per logical pixel and the time in
   seconds, until the user closes the window. `on_frame` draws through
   `tessera_present`. The result is empty, or why the window could not
   be opened or drawn. */
zane_bytes tessera_run(void *app, zane_bytes title, double width, double height,
                       void (*on_frame)(void *app, zane_span events, double width, double height, double scale, double time));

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

/* Draws the list of `tessera_quad`s into the window whose frame is running. */
void tessera_present(tessera_windows *windows, zane_span quads);

/* Draws the list of `tessera_quad`s on the GPU into a transparent image of
   `width` by `height` pixels, and returns four bytes per pixel, with
   straight alpha. The result is empty when the GPU could not draw, and
   `tessera_failure` then returns the reason. */
zane_bytes tessera_render(tessera_windows *windows, zane_span quads, int32_t width, int32_t height);

/* Why the last `tessera_offscreen` made no renderer, or the last
   `tessera_render` drew nothing. */
zane_bytes tessera_failure(const tessera_windows *windows);
