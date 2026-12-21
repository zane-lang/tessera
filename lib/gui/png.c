/* PNG encoding and decoding for golden images, through the vendored
   stb_image_write and stb_image. Every function writes only the memory it
   allocates, so Zane may evaluate a call while it compiles (spec ffi.md
   §5.4). STBI_NO_FAILURE_STRINGS removes the decoder's one global write,
   its failure reason. */

#include <string.h>

#include "png.h"

#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#define STBI_ONLY_PNG
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

static zane_bytes tessera_png_copy(const unsigned char *bytes, size_t size) {
  zane_bytes out = {0, 0};
  if (!bytes || size == 0) return out;
  uint8_t *copy = zane_bytes_alloc(size);
  memcpy(copy, bytes, size);
  out.data = copy;
  out.size = size;
  return out;
}

zane_bytes tessera_png_encode(int32_t width, int32_t height, zane_bytes rgba) {
  zane_bytes empty = {0, 0};
  if (width <= 0 || height <= 0 || rgba.size != (size_t)width * (size_t)height * 4) return empty;
  int length = 0;
  unsigned char *png = stbi_write_png_to_mem(rgba.data, width * 4, width, height, 4, &length);
  zane_bytes out = tessera_png_copy(png, (size_t)length);
  STBIW_FREE(png);
  return out;
}

static int tessera_png_info(zane_bytes png, int *width, int *height) {
  int channels = 0;
  if (png.size == 0 || png.size > 0x7fffffff) return 0;
  return stbi_info_from_memory(png.data, (int)png.size, width, height, &channels);
}

int32_t tessera_png_width(zane_bytes png) {
  int width = 0, height = 0;
  return tessera_png_info(png, &width, &height) ? width : 0;
}

int32_t tessera_png_height(zane_bytes png) {
  int width = 0, height = 0;
  return tessera_png_info(png, &width, &height) ? height : 0;
}

zane_bytes tessera_png_pixels(zane_bytes png) {
  zane_bytes empty = {0, 0};
  int width = 0, height = 0, channels = 0;
  if (!tessera_png_info(png, &width, &height)) return empty;
  unsigned char *pixels = stbi_load_from_memory(png.data, (int)png.size, &width, &height, &channels, 4);
  zane_bytes out = tessera_png_copy(pixels, (size_t)width * (size_t)height * 4);
  stbi_image_free(pixels);
  return out;
}
