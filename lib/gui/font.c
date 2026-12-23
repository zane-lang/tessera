/* Font metrics and glyph coverage through the vendored stb_truetype. Every
   function writes only the memory it allocates, so Zane may evaluate a call
   while it compiles (spec ffi.md §5.4). stb_truetype does not check the
   offsets in a font file, so a program must trust the fonts it loads. */

#include <math.h>
#include <string.h>

#include "font.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include "inter.h"

/* The largest size a glyph is drawn at, in pixels per em. It bounds the
   bitmap's memory and keeps every coordinate inside an `int`. */
#define LARGEST_SIZE 8192.0f

static void tessera_put(uint8_t *at, int32_t value) {
  uint32_t v = (uint32_t)value;
  for (int i = 0; i < 4; i++) at[i] = (uint8_t)(v >> (8 * i));
}

static int tessera_font_open(zane_bytes font, stbtt_fontinfo *info) {
  if (font.size < 12 || font.size > 0x7fffffff) return 0;
  int offset = stbtt_GetFontOffsetForIndex(font.data, 0);
  return offset >= 0 && stbtt_InitFont(info, font.data, offset);
}

/* The last code point the font may map. A character map of format 12
   lists its ranges in order, so the last range holds the last code point.
   The other formats that stb_truetype reads stop at U+FFFF. */
static int tessera_last_code_point(const stbtt_fontinfo *info) {
  stbtt_uint8 *map = info->data + info->index_map;
  if (ttUSHORT(map) != 12) return 0xFFFF;
  stbtt_uint32 ranges = ttULONG(map + 12);
  if (ranges == 0) return 0;
  stbtt_uint32 last = ttULONG(map + 16 + (size_t)(ranges - 1) * 12 + 4);
  return last < 0x10FFFF ? (int)last : 0x10FFFF;
}

zane_bytes tessera_font_standard(void) {
  zane_bytes out = {0, 0};
  uint8_t *copy = zane_bytes_alloc(sizeof tessera_inter);
  memcpy(copy, tessera_inter, sizeof tessera_inter);
  out.data = copy;
  out.size = sizeof tessera_inter;
  return out;
}

zane_bytes tessera_font_metrics(zane_bytes font) {
  zane_bytes out = {0, 0};
  stbtt_fontinfo info;
  if (!tessera_font_open(font, &info)) return out;
  float scale = stbtt_ScaleForMappingEmToPixels(&info, 1.0f);
  if (!(scale > 0.0f)) return out;
  size_t count = 0;
  int last = tessera_last_code_point(&info);
  for (int code = 1; code <= last; code++)
    if (stbtt_FindGlyphIndex(&info, code)) count++;
  uint8_t *bytes = zane_bytes_alloc(20 + count * 12);
  int ascent, descent, gap, advance;
  stbtt_GetFontVMetrics(&info, &ascent, &descent, &gap);
  stbtt_GetGlyphHMetrics(&info, 0, &advance, 0);
  tessera_put(bytes, (int32_t)(1.0f / scale + 0.5f));
  tessera_put(bytes + 4, ascent);
  tessera_put(bytes + 8, -descent);
  tessera_put(bytes + 12, gap);
  tessera_put(bytes + 16, advance);
  uint8_t *at = bytes + 20;
  for (int code = 1; code <= last; code++) {
    int glyph = stbtt_FindGlyphIndex(&info, code);
    if (!glyph) continue;
    stbtt_GetGlyphHMetrics(&info, glyph, &advance, 0);
    tessera_put(at, code);
    tessera_put(at + 4, glyph);
    tessera_put(at + 8, advance);
    at += 12;
  }
  out.data = bytes;
  out.size = 20 + count * 12;
  return out;
}

static stbtt_int16 tessera_unit(double v) { return (stbtt_int16)floor((v < -32767 ? -32767 : v > 32767 ? 32767 : v) + 0.5); }

/* Turns the outline `v` of `count` vertices clockwise by `turn`. An outline has y
   growing upwards. */
static void tessera_turn(stbtt_vertex *v, int count, float turn) {
  double c = cos(turn), s = sin(turn);
  for (int i = 0; i < count; i++) {
    double x = v[i].x, y = v[i].y, cx = v[i].cx, cy = v[i].cy;
    v[i].x = tessera_unit(x * c + y * s), v[i].y = tessera_unit(y * c - x * s);
    v[i].cx = tessera_unit(cx * c + cy * s), v[i].cy = tessera_unit(cy * c - cx * s);
    /* stb_truetype sets the second control point of a cubic curve only. */
    if (v[i].type != STBTT_vcubic) continue;
    double cx1 = v[i].cx1, cy1 = v[i].cy1;
    v[i].cx1 = tessera_unit(cx1 * c + cy1 * s), v[i].cy1 = tessera_unit(cy1 * c - cx1 * s);
  }
}

/* The box in font units that holds every point and control point of `v`. */
static void tessera_bounds(const stbtt_vertex *v, int count, int box[4]) {
  box[0] = box[1] = 32767, box[2] = box[3] = -32768;
  for (int i = 0; i < count; i++) {
    int points = v[i].type == STBTT_vcubic ? 3 : v[i].type == STBTT_vcurve ? 2 : 1;
    int xs[3] = {v[i].x, v[i].cx, 0}, ys[3] = {v[i].y, v[i].cy, 0};
    if (points == 3) xs[2] = v[i].cx1, ys[2] = v[i].cy1;
    for (int k = 0; k < points; k++) {
      if (xs[k] < box[0]) box[0] = xs[k];
      if (ys[k] < box[1]) box[1] = ys[k];
      if (xs[k] > box[2]) box[2] = xs[k];
      if (ys[k] > box[3]) box[3] = ys[k];
    }
  }
}

/* `tessera_font_glyph` for a glyph that is turned. */
static zane_bytes tessera_turned_glyph(const stbtt_fontinfo *info, int32_t glyph, float scale, float shift_x, float shift_y, float turn) {
  zane_bytes out = {0, 0};
  stbtt_vertex *outline = NULL;
  int count = stbtt_GetGlyphShape(info, glyph, &outline);
  int box[4];
  tessera_turn(outline, count, turn);
  tessera_bounds(outline, count, box);
  int x0 = (int)floorf((float)box[0] * scale + shift_x), y0 = (int)floorf((float)-box[3] * scale + shift_y);
  int width = (int)ceilf((float)box[2] * scale + shift_x) - x0, height = (int)ceilf((float)-box[1] * scale + shift_y) - y0;
  if (count > 0 && width > 0 && height > 0) {
    size_t length = 16 + (size_t)width * (size_t)height;
    uint8_t *bytes = zane_bytes_alloc(length);
    memset(bytes, 0, length);
    tessera_put(bytes, x0);
    tessera_put(bytes + 4, y0);
    tessera_put(bytes + 8, width);
    tessera_put(bytes + 12, height);
    stbtt__bitmap bitmap = {width, height, width, bytes + 16};
    stbtt_Rasterize(&bitmap, 0.35f, outline, count, scale, scale, shift_x, shift_y, x0, y0, 1, info->userdata);
    out.data = bytes;
    out.size = length;
  }
  stbtt_FreeShape(info, outline);
  return out;
}

zane_bytes tessera_font_glyph(zane_bytes font, int32_t glyph, float size, float shift_x, float shift_y, float turn) {
  zane_bytes out = {0, 0};
  stbtt_fontinfo info;
  if (!tessera_font_open(font, &info) || glyph < 0 || glyph >= info.numGlyphs || !(size > 0.0f && size <= LARGEST_SIZE) || !isfinite(turn)) return out;
  float scale = stbtt_ScaleForMappingEmToPixels(&info, size);
  if (turn != 0.0f) return tessera_turned_glyph(&info, glyph, scale, shift_x, shift_y, turn);
  int x0, y0, x1, y1;
  stbtt_GetGlyphBitmapBoxSubpixel(&info, glyph, scale, scale, shift_x, shift_y, &x0, &y0, &x1, &y1);
  int width = x1 - x0, height = y1 - y0;
  if (width <= 0 || height <= 0) return out;
  size_t length = 16 + (size_t)width * (size_t)height;
  uint8_t *bytes = zane_bytes_alloc(length);
  memset(bytes, 0, length);
  tessera_put(bytes, x0);
  tessera_put(bytes + 4, y0);
  tessera_put(bytes + 8, width);
  tessera_put(bytes + 12, height);
  stbtt_MakeGlyphBitmapSubpixel(&info, bytes + 16, width, height, width, scale, scale, shift_x, shift_y, glyph);
  out.data = bytes;
  out.size = length;
  return out;
}
