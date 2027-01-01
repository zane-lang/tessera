/* Draws tessera's primitives in one Cambrian `surface` node, and passes the
   surface's events to the app. The records are those of wit/ui.wit, in the
   component model's layout for a 32-bit memory. */
#include "surface.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#include "inter.h"

#define TREE(name) __attribute__((import_module("browser:ui/tree@0.1.0"), import_name(name)))
typedef uint32_t address;
#define AT(p) ((address)(uintptr_t)(p))

TREE("create-node") void tree_create_node(int32_t, int32_t);
TREE("set-style") void tree_set_style(int32_t, address, address);
TREE("set-drawing") void tree_set_drawing(int32_t, address, address);
TREE("append-child") void tree_append_child(int32_t, int32_t);
TREE("listen") void tree_listen(int32_t, int32_t);
TREE("commit") void tree_commit(void);

typedef struct { uint8_t r, g, b, a; } color;
typedef struct { uint8_t kind; float v[6]; } segment;
typedef struct {
	uint8_t kind;
	union {
		struct {
			float x, y, width, height, radius;
			uint8_t filled;
			color fill;
			_Alignas(4) uint8_t bordered;
			float border;
			color edge;
		} rect;
		struct { address segments, count; color color; } fill;
		struct { address segments, count; float width; color color; } stroke;
	} as;
} command;
_Static_assert(sizeof(segment) == 28 && sizeof(command) == 44, "the component model's layout");

enum { SURFACE = 1, MOVE = 0, LINE, QUAD, CUBIC, CLOSE };

static surface_shape *shown;
static size_t shown_count;
static command *commands;
static size_t command_count, command_room;
static segment *segments;
static size_t segment_count, segment_room;

static void *grown(void *list, size_t *room, size_t need, size_t each) {
	if (need <= *room) return list;
	*room = need * 2;
	return realloc(list, *room * each);
}
static command *add_command(int kind) {
	commands = grown(commands, &command_room, command_count + 1, sizeof *commands);
	command *c = &commands[command_count++];
	memset(c, 0, sizeof *c);
	c->kind = (uint8_t)kind;
	return c;
}
static void add_segment(int kind, float a, float b, float c, float d, float e, float f) {
	segments = grown(segments, &segment_room, segment_count + 1, sizeof *segments);
	segments[segment_count++] = (segment){(uint8_t)kind, {a, b, c, d, e, f}};
}
/* `segments` moves as it grows, so a path holds the index of its first
   segment until the drawing is done. */
static void add_path(size_t first, color ink, float width) {
	command *c = add_command(width > 0 ? 2 : 1);
	c->as.fill.segments = (address)first;
	c->as.fill.count = (address)(segment_count - first);
	if (width > 0) c->as.stroke.width = width, c->as.stroke.color = ink;
	else c->as.fill.color = ink;
}

static uint8_t byte(float v) { return (uint8_t)(fminf(fmaxf(v, 0), 1) * 255 + 0.5f); }

/* A gradient draws in the colour halfway. */
static color ink_of(const surface_shape *s) {
	float t = s->style ? 0.5f : 0;
#define MIX(part) byte(s->part + (s->last_##part - s->part) * t)
	return (color){MIX(red), MIX(green), MIX(blue), MIX(alpha)};
#undef MIX
}

static void add_rect(float x0, float y0, float x1, float y1, float radius, color ink, float stroke) {
	command *c = add_command(0);
	c->as.rect.x = x0, c->as.rect.y = y0, c->as.rect.width = x1 - x0, c->as.rect.height = y1 - y0;
	c->as.rect.radius = radius;
	if (stroke > 0) c->as.rect.bordered = 1, c->as.rect.border = stroke, c->as.rect.edge = ink;
	else c->as.rect.filled = 1, c->as.rect.fill = ink;
}

static void add_ellipse(const surface_shape *s, color ink) {
	float inset = s->stroke / 2, k = 0.5522848f;
	float cx = (s->x0 + s->x1) / 2, cy = (s->y0 + s->y1) / 2;
	float rx = (s->x1 - s->x0) / 2 - inset, ry = (s->y1 - s->y0) / 2 - inset;
	size_t first = segment_count;
	add_segment(MOVE, cx + rx, cy, 0, 0, 0, 0);
	add_segment(CUBIC, cx + rx, cy + k * ry, cx + k * rx, cy + ry, cx, cy + ry);
	add_segment(CUBIC, cx - k * rx, cy + ry, cx - rx, cy + k * ry, cx - rx, cy);
	add_segment(CUBIC, cx - rx, cy - k * ry, cx - k * rx, cy - ry, cx, cy - ry);
	add_segment(CUBIC, cx + k * rx, cy - ry, cx + rx, cy - k * ry, cx + rx, cy);
	add_segment(CLOSE, 0, 0, 0, 0, 0, 0);
	add_path(first, ink, s->stroke);
}

static void add_arc(const surface_shape *s, color ink) {
	size_t first = segment_count;
	for (int i = 0; i <= 32; i++) {
		float turn = s->r1 + s->r2 * (float)i / 32;
		add_segment(i ? LINE : MOVE, s->x0 + s->r0 * cosf(turn), s->y0 + s->r0 * sinf(turn), 0, 0, 0, 0);
	}
	add_path(first, ink, s->stroke);
}

static stbtt_fontinfo font;
typedef struct { stbtt_vertex *points; int count, read; } outline;
static outline outlines[4096];

static void add_glyph(const surface_shape *s, color ink) {
	if (s->glyph < 0 || s->glyph >= 4096) return;
	outline *o = &outlines[s->glyph];
	if (!o->read) o->count = stbtt_GetGlyphShape(&font, s->glyph, &o->points), o->read = 1;
	if (!o->count) return;
	float scale = stbtt_ScaleForMappingEmToPixels(&font, s->r0), c = cosf(s->r1) * scale, n = sinf(s->r1) * scale;
	size_t first = segment_count;
#define X(a, b) (s->x0 + (float)(a) * c + (float)(b) * n)
#define Y(a, b) (s->y0 + (float)(a) * n - (float)(b) * c)
	for (int i = 0; i < o->count; i++) {
		stbtt_vertex v = o->points[i];
		if (v.type == STBTT_vmove && i) add_segment(CLOSE, 0, 0, 0, 0, 0, 0);
		if (v.type == STBTT_vcurve) add_segment(QUAD, X(v.cx, v.cy), Y(v.cx, v.cy), X(v.x, v.y), Y(v.x, v.y), 0, 0);
		else if (v.type == STBTT_vcubic)
			add_segment(CUBIC, X(v.cx, v.cy), Y(v.cx, v.cy), X(v.cx1, v.cy1), Y(v.cx1, v.cy1), X(v.x, v.y), Y(v.x, v.y));
		else add_segment(v.type == STBTT_vmove ? MOVE : LINE, X(v.x, v.y), Y(v.x, v.y), 0, 0, 0, 0);
	}
	add_segment(CLOSE, 0, 0, 0, 0, 0, 0);
	add_path(first, ink, 0);
}

/* A surface has no clip, so a shape outside its clip rectangle is left out, a
   filled rectangle is cut to it, and any other shape draws whole. */
static void add_shape(const surface_shape *s) {
	color ink = ink_of(s);
	if (!ink.a || s->cx1 <= s->cx0 || s->cy1 <= s->cy0) return;
	float grow = s->shape == 7 ? s->r0 : 0;
	float left = fminf(s->x0, s->x1), right = fmaxf(s->x0, s->x1), top = fminf(s->y0, s->y1), bottom = fmaxf(s->y0, s->y1);
	if (s->shape != 4 && (right + grow < s->cx0 || left > s->cx1 || bottom < s->cy0 || top - grow > s->cy1)) return;
	switch (s->shape) {
	case 1:
		if (s->stroke > 0) add_rect(s->x0, s->y0, s->x1, s->y1, s->r0, ink, s->stroke);
		else add_rect(fmaxf(s->x0, s->cx0), fmaxf(s->y0, s->cy0), fminf(s->x1, s->cx1), fminf(s->y1, s->cy1), s->r0, ink, 0);
		break;
	case 2:
		ink.a /= 4;
		for (int i = 0; i < 4; i++) {
			float by = s->blur * ((float)i / 4 - 0.375f);
			add_rect(s->x0 - by, s->y0 - by, s->x1 + by, s->y1 + by, s->r0 + fmaxf(by, 0), ink, 0);
		}
		break;
	case 3: add_ellipse(s, ink); break;
	case 4: add_arc(s, ink); break;
	case 5: {
		size_t first = segment_count;
		add_segment(MOVE, s->x0, s->y0, 0, 0, 0, 0);
		add_segment(LINE, s->x1, s->y1, 0, 0, 0, 0);
		add_path(first, ink, s->stroke);
		break;
	}
	case 7: add_glyph(s, ink); break;
	case 8: {
		size_t first = segment_count;
		add_segment(MOVE, s->x0, s->y0, 0, 0, 0, 0);
		add_segment(LINE, s->x1, s->y1, 0, 0, 0, 0);
		add_segment(LINE, s->x1, s->y1 + s->r1, 0, 0, 0, 0);
		add_segment(LINE, s->x0, s->y0 + s->r0, 0, 0, 0, 0);
		add_segment(CLOSE, 0, 0, 0, 0, 0, 0);
		add_path(first, ink, 0);
	}
	}
}

/* Draws `shapes`, and returns whether the surface showed others before. */
bool surface_draw(zane_span shapes) {
	size_t bytes = shapes.count * sizeof(surface_shape);
	if (shapes.count == shown_count && shown && !memcmp(shown, shapes.data, bytes)) return false;
	shown = realloc(shown, bytes + 1);
	memcpy(shown, shapes.data, bytes);
	shown_count = shapes.count;
	command_count = segment_count = 0;
	for (size_t i = 0; i < shown_count; i++) add_shape(&shown[i]);
	for (size_t i = 0; i < command_count; i++)
		if (commands[i].kind) commands[i].as.fill.segments = AT(segments + commands[i].as.fill.segments);
	tree_set_drawing(SURFACE, AT(commands), (address)command_count);
	tree_commit();
	return true;
}

void surface_start(void) {
	stbtt_InitFont(&font, tessera_inter, 0);
	/* The styles `width` and `height`, both the whole of the parent's. */
	static struct { uint8_t style, pad[3], length, more[3]; float part; uint8_t rest[12]; } full[2] = {
		{.style = 7, .length = 1, .part = 1}, {.style = 8, .length = 1, .part = 1}};
	tree_create_node(SURFACE, 4);
	tree_set_style(SURFACE, AT(full), 2);
	tree_append_child(0, SURFACE);
	tree_listen(SURFACE, 2);
	tree_listen(SURFACE, 3);
	tree_commit();
}

void *tasks_new(void);
void tasks_resized(void *app, double width, double height);
void tasks_pointer(void *app, int32_t what, double x, double y);

static void *app;

__attribute__((export_name("init"))) void app_init(address url, address size) {
	app = tasks_new();
	/* The address of an empty string names no memory to free. */
	if (size) free((void *)(uintptr_t)url);
}

static float number(int32_t bits) {
	float v;
	memcpy(&v, &bits, sizeof v);
	return v;
}

/* `kind` is the event's case: 2 a size, 3 to 5 the pointer down, moved, up. */
__attribute__((export_name("on-event"))) void app_event(int32_t node, int32_t kind, int32_t a, int32_t b, int32_t c, int32_t d, int32_t e,
	int32_t shift, int32_t control, int32_t alt, int32_t command) {
	(void)node, (void)c, (void)d, (void)e, (void)shift, (void)control, (void)alt, (void)command;
	if (kind == 2) tasks_resized(app, number(a), number(b));
	if (kind >= 3) tasks_pointer(app, kind, number(a), number(b));
}

__attribute__((export_name("on-response")))
void app_response(int32_t id, int32_t failed, int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) {
	(void)id, (void)failed, (void)a, (void)b, (void)c, (void)d, (void)e;
}
