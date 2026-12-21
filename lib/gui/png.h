#include <zane_ffi.h>

/* Encodes `height` rows of `width` pixels, four bytes each (RGBA), as a PNG
   file. Gives an empty view when the encoder fails. */
zane_bytes tessera_png_encode(int32_t width, int32_t height, zane_bytes rgba);

/* The width and height of the PNG image `png`, or 0 when `png` is no PNG
   image the decoder reads. */
int32_t tessera_png_width(zane_bytes png);
int32_t tessera_png_height(zane_bytes png);

/* The pixels of the PNG image `png`, four bytes each (RGBA), row by row from
   the top; an empty view when `png` is no PNG image the decoder reads. */
zane_bytes tessera_png_pixels(zane_bytes png);
