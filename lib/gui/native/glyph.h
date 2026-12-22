/* The glyph rasterizer in font.c, for the GPU renderer's atlas. */
#ifndef TESSERA_GLYPH_H
#define TESSERA_GLYPH_H

#include <stddef.h>
#include <stdint.h>

/* The font file the package ships. */
const uint8_t *tessera_shipped_font(size_t *size);

/* The pixels that `glyph` covers at `size` pixels per em with its origin
   moved right by `shift_x` of a pixel. Returns 0 when it covers none, or
   when the font or the size does not fit `tessera_font_glyph`. */
typedef struct tessera_glyph_box { int left, top, width, height; } tessera_glyph_box;
int tessera_glyph_bounds(const uint8_t *font, size_t font_size, int32_t glyph, float size, float shift_x, tessera_glyph_box *box);

/* Writes the coverage of that glyph, one byte per pixel in rows of `stride`
   bytes, to `out`. */
void tessera_glyph_draw(const uint8_t *font, size_t font_size, int32_t glyph, float size, float shift_x,
                        tessera_glyph_box box, uint8_t *out, size_t stride);

#endif
