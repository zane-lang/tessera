#include <stdbool.h>
#include <zane_ffi.h>

/* A primitive of tessera's draw list, as `_Shape` in tasks.zn. */
typedef struct {
	float x0, y0, x1, y1, r0, r1, r2, r3, cx0, cy0, cx1, cy1;
	float red, green, blue, alpha, last_red, last_green, last_blue, last_alpha;
	float stroke, blur;
	int32_t shape, style, glyph;
} surface_shape;

void surface_start(void);
bool surface_draw(zane_span shapes);
