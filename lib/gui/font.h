#include <zane_ffi.h>

/* The font file the package ships, Inter Regular. */
zane_bytes tessera_font_standard(void);

/* The metrics of the TrueType or OpenType font file `font`, as little-endian
   32-bit integers in font units: the units per em, the ascent, the descent
   (positive downwards) and the line gap, the advance of the glyph 0, then the
   code point, glyph and advance of every code point from U+0001 to U+1FFFF
   that the font maps, in order.
   An empty view when stb_truetype cannot read `font`. */
zane_bytes tessera_font_metrics(zane_bytes font);

/* The coverage of `glyph` at `size` pixels per em, with its origin at the
   fraction (`shift_x`, `shift_y`) of a pixel: the left and top edge relative
   to the origin's pixel, the width and the height, as little-endian 32-bit
   integers, then one byte per pixel, row by row from the top. An empty view
   when `size` is not above 0 and at most 8192, when the font has no such
   glyph, or when the glyph covers no pixel, as a space does. */
zane_bytes tessera_font_glyph(zane_bytes font, int32_t glyph, float size, float shift_x, float shift_y);
