/* Shows tessera's drawings as Cambrian nodes, and passes Cambrian's events to the
   app. Each picture becomes a tree of nodes, and Cambrian gets the differences
   from the tree that it shows. The records are those of wit/ui.wit, in the
   component model's layout for a 32-bit memory. */
#include "../cambrian.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#define TREE(name) __attribute__((import_module("browser:ui/tree@0.1.0"), import_name(name)))
typedef uint32_t address;
#define AT(p) ((address)(uintptr_t)(p))

TREE("create-node") void tree_create_node(int32_t, int32_t);
TREE("set-text") void tree_set_text(int32_t, address, address);
TREE("set-style") void tree_set_style(int32_t, address, address);
TREE("set-semantics") void tree_set_semantics(int32_t, int32_t, int32_t, address, address);
TREE("set-drawing") void tree_set_drawing(int32_t, address, address);
TREE("append-child") void tree_append_child(int32_t, int32_t);
TREE("insert-before") void tree_insert_before(int32_t, int32_t, int32_t);
TREE("remove") void tree_remove(int32_t);
TREE("listen") void tree_listen(int32_t, int32_t);
TREE("unlisten") void tree_unlisten(int32_t, int32_t);
TREE("commit") void tree_commit(void);

static void *grown(void *list, size_t *room, size_t need, size_t each) {
	if (need <= *room) return list;
	*room = need * 2;
	return realloc(list, *room * each);
}

/* ---- Drawings in a surface ---- */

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

enum { MOVE, LINE, QUAD, CUBIC, CLOSE };
enum { RECT = 1, SHADOW, ELLIPSE, ARC, STRAIGHT, IMAGE, GLYPH, STRIP };

static command *commands;
static size_t command_count, command_room;
static segment *segments;
static size_t segment_count, segment_room;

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

static bool near(float a, float b) { return fabsf(a - b) < 0.05f; }
static uint8_t byte(float v) { return (uint8_t)(fminf(fmaxf(v, 0), 1) * 255 + 0.5f); }

/* The colour at the part `t` of a gradient. */
static color mixed(const tessera_entry *s, float t) {
#define MIX(part) byte(s->part + (s->last_##part - s->part) * t)
	return (color){MIX(red), MIX(green), MIX(blue), MIX(alpha)};
#undef MIX
}

/* The colour of a whole shape: a gradient's colour is its halfway colour. */
static color ink_of(const tessera_entry *s) { return mixed(s, s->style ? 0.5f : 0); }

static void add_rect(float x0, float y0, float x1, float y1, float radius, color ink, float stroke) {
	command *c = add_command(0);
	c->as.rect.x = x0, c->as.rect.y = y0, c->as.rect.width = x1 - x0, c->as.rect.height = y1 - y0;
	c->as.rect.radius = radius;
	if (stroke > 0) c->as.rect.bordered = 1, c->as.rect.border = stroke, c->as.rect.edge = ink;
	else c->as.rect.filled = 1, c->as.rect.fill = ink;
}

static void add_ellipse(const tessera_entry *s, color ink) {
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

static void add_arc(const tessera_entry *s, color ink) {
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

static void add_glyph(const tessera_entry *s, color ink) {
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

/* How far the corner of the radius `r` at the distance `d` from the edge cuts in. */
static float corner(float r, float d) {
	if (d >= r) return 0;
	d = r - fmaxf(d, 0);
	return r - sqrtf(fmaxf(r * r - d * d, 0));
}

/* Draws a rectangle whose gradient runs along x or y as bands of one colour
   each, and returns false for another gradient. */
static bool add_gradient(const tessera_entry *s) {
	bool across = near(s->from_y, s->to_y), down = near(s->from_x, s->to_x);
	if (s->shape != RECT || s->style != 1 || s->stroke > 0 || across == down) return false;
	float start = across ? s->x0 : s->y0, end = across ? s->x1 : s->y1;
	float from = across ? s->from_x : s->from_y, to = across ? s->to_x : s->to_y;
	int count = (int)fminf(fmaxf(ceilf(end - start), 1), 512);
	color before = {0};
	bool square = s->r0 + s->r1 + s->r2 + s->r3 == 0, opaque = s->alpha >= 1 && s->last_alpha >= 1;
	float step = (end - start) / (float)count, first = start;
	for (int i = 0; i <= count; i++) {
		float at = start + step * (float)i;
		color ink = mixed(s, fminf(fmaxf((at + step / 2 - from) / (to - from), 0), 1));
		if (i && i < count && square && !memcmp(&ink, &before, sizeof ink)) continue;
		if (i && before.a) {
			/* An opaque band runs on below the later bands, which leaves no seam. */
			float a = first, b = square && opaque ? end : at, middle = (a + b) / 2;
			float low = across ? fmaxf(corner(s->r0, middle - start), corner(s->r1, end - middle)) : fmaxf(corner(s->r0, middle - start), corner(s->r3, end - middle));
			float high = across ? fmaxf(corner(s->r3, middle - start), corner(s->r2, end - middle)) : fmaxf(corner(s->r1, middle - start), corner(s->r2, end - middle));
			if (across) add_rect(a, s->y0 + low, b, s->y1 - high, 0, before, 0);
			else add_rect(s->x0 + low, a, s->x1 - high, b, 0, before, 0);
		}
		first = at, before = ink;
	}
	return true;
}

/* Draws the strips at the start of `s`, which has `count` shapes, and returns how
   many it drew. Strips of one colour that touch become one path, because two
   edges at the same place would leave a seam. */
static size_t add_strips(const tessera_entry *s, size_t count) {
	color ink = ink_of(s);
	size_t run = 1;
	while (run < count && s[run].shape == STRIP && !s[run].style) {
		color other = ink_of(&s[run]);
		if (memcmp(&other, &ink, sizeof ink)) break;
		run++;
	}
	bool *drawn = calloc(run, sizeof *drawn);
	size_t *chain = malloc(run * sizeof *chain);
	for (size_t i = 0; i < run; i++) {
		if (drawn[i]) continue;
		size_t length = 0;
		chain[length++] = i;
		for (size_t j = i + 1; j < run && j < chain[length - 1] + 64; j++) {
			const tessera_entry *a = &s[chain[length - 1]], *b = &s[j];
			if (drawn[j] || !near(a->x1, b->x0) || !near(a->y1, b->y0) || !near(a->y1 + a->r1, b->y0 + b->r0)) continue;
			drawn[j] = true;
			chain[length++] = j;
		}
		size_t first = segment_count;
		add_segment(MOVE, s[i].x0, s[i].y0, 0, 0, 0, 0);
		for (size_t k = 0; k < length; k++) add_segment(LINE, s[chain[k]].x1, s[chain[k]].y1, 0, 0, 0, 0);
		for (size_t k = length; k--;) add_segment(LINE, s[chain[k]].x1, s[chain[k]].y1 + s[chain[k]].r1, 0, 0, 0, 0);
		add_segment(LINE, s[i].x0, s[i].y0 + s[i].r0, 0, 0, 0, 0);
		add_segment(CLOSE, 0, 0, 0, 0, 0, 0);
		add_path(first, ink, 0);
	}
	free(drawn), free(chain);
	return run;
}

static void add_shape(const tessera_entry *s) {
	if (s->style && add_gradient(s)) return;
	color ink = ink_of(s);
	size_t first = segment_count;
	switch (s->shape) {
	case RECT: add_rect(s->x0, s->y0, s->x1, s->y1, s->r0, ink, s->stroke); break;
	case SHADOW:
		ink.a /= 4;
		for (int i = 0; i < 4; i++) {
			float by = s->blur * ((float)i / 4 - 0.375f);
			add_rect(s->x0 - by, s->y0 - by, s->x1 + by, s->y1 + by, s->r0 + fmaxf(by, 0), ink, 0);
		}
		break;
	case ELLIPSE: add_ellipse(s, ink); break;
	case ARC: add_arc(s, ink); break;
	case STRAIGHT:
		add_segment(MOVE, s->x0, s->y0, 0, 0, 0, 0);
		add_segment(LINE, s->x1, s->y1, 0, 0, 0, 0);
		add_path(first, ink, s->stroke);
		break;
	case GLYPH: add_glyph(s, ink); break;
	}
}

/* ---- The tree of one picture ---- */

enum { BOX, TEXT, SCROLL, INPUT, SURFACE }; /* `node-kind` */
enum { CLICK, TEXT_CHANGED, RESIZED, POINTER, WHEEL, KEYS }; /* `event-kind` */
enum { NO_ROLE, BUTTON }; /* `role` */

/* The values of a style. A position is measured from the parent's corner. */
typedef struct {
	float x, y, width, height;
	float border, radius, opacity, size;
	color ground, edge, ink;
	int32_t cuts, centers, cursor, transition, appear;
} look;

typedef struct node {
	int32_t kind, id, role, clicks;
	look look;
	/* The width by tessera's measure. */
	float measured;
	/* The edges of all that the node shows inside, measured from its corner. */
	float left, top, right, bottom;
	char *text, *label;
	tessera_entry *shapes;
	size_t shape_count, shape_room;
	struct node *parent, **kids;
	size_t kid_count, kid_room;
} node;

static char *copied(const char *text, size_t length) {
	char *copy = malloc(length + 1);
	memcpy(copy, text, length);
	copy[length] = 0;
	return copy;
}

static node *add_node(node *parent, int kind, float x0, float y0, float x1, float y1) {
	node *n = calloc(1, sizeof *n);
	n->kind = kind;
	n->look = (look){.x = x0, .y = y0, .width = fmaxf(x1 - x0, 0), .height = fmaxf(y1 - y0, 0), .opacity = 1};
	n->measured = n->look.width;
	n->left = n->top = INFINITY, n->right = n->bottom = -INFINITY;
	n->text = copied("", 0), n->label = copied("", 0);
	n->parent = parent;
	if (parent) {
		parent->kids = grown(parent->kids, &parent->kid_room, parent->kid_count + 1, sizeof *parent->kids);
		parent->kids[parent->kid_count++] = n;
	}
	return n;
}

static void free_node(node *n) {
	if (!n) return;
	for (size_t i = 0; i < n->kid_count; i++) free_node(n->kids[i]);
	free(n->kids), free(n->shapes), free(n->text), free(n->label), free(n);
}

/* A shape that no box shows joins the surface before it, or starts one. */
static void add_drawn(node *parent, const tessera_entry *e) {
	float grow = 1, x0 = fminf(e->x0, e->x1), x1 = fmaxf(e->x0, e->x1), y0 = fminf(e->y0, e->y1), y1 = fmaxf(e->y0, e->y1);
	switch (e->shape) {
	case SHADOW: grow += e->blur; break;
	case STRAIGHT: grow += e->stroke / 2; break;
	case ARC: x1 = x0 = e->x0, y1 = y0 = e->y0, grow += e->r0 + e->stroke; break;
	case GLYPH: x1 = x0, y1 = y0, grow += e->r0; break;
	case STRIP:
		y0 = fminf(y0, fminf(e->y0 + e->r0, e->y1 + e->r1));
		y1 = fmaxf(y1, fmaxf(e->y0 + e->r0, e->y1 + e->r1));
	}
	x0 = floorf(x0 - grow), y0 = floorf(y0 - grow), x1 = ceilf(x1 + grow), y1 = ceilf(y1 + grow);
	node *s = parent->kid_count ? parent->kids[parent->kid_count - 1] : NULL;
	if (s && s->kind == SURFACE) {
		look *l = &s->look;
		float right = fmaxf(l->x + l->width, x1), bottom = fmaxf(l->y + l->height, y1);
		l->x = fminf(l->x, x0), l->y = fminf(l->y, y0);
		l->width = right - l->x, l->height = bottom - l->y;
		s->measured = l->width;
	} else s = add_node(parent, SURFACE, x0, y0, x1, y1);
	s->shapes = grown(s->shapes, &s->shape_room, s->shape_count + 1, sizeof *s->shapes);
	s->shapes[s->shape_count++] = *e;
}

/* `many` is whether the shape is one of a long run, such as the cells of a heat
   map, which one surface draws for less than a box each would cost. */
static void add_entry_shape(node *parent, const tessera_entry *e, bool many) {
	color ink = ink_of(e);
	if (!ink.a && !e->style) return;
	float width = e->x1 - e->x0, height = e->y1 - e->y0;
	bool even = near(e->r0, e->r1) && near(e->r0, e->r2) && near(e->r0, e->r3);
	bool round = e->shape == ELLIPSE && near(width, height);
	if (many || e->style || !(round || (e->shape == RECT && even))) {
		add_drawn(parent, e);
		return;
	}
	node *n = add_node(parent, BOX, e->x0, e->y0, e->x1, e->y1);
	n->look.radius = round ? width / 2 : e->r0;
	if (e->stroke > 0) n->look.border = e->stroke, n->look.edge = ink;
	else n->look.ground = ink;
}

/* The room for a text of this width by tessera's measure, in a font wider than Inter. */
static float room_for(float width) { return width * 1.3f + 16; }

/* The text stands in the middle of a box as tall as tessera's line, because
   Cambrian's lines are taller. The box leaves room for a font wider than
   Inter, so the text stays on one line. */
static void add_words(node *parent, const tessera_entry *e, const char *texts) {
	float width = room_for(e->x1 - e->x0);
	node *line = add_node(parent, BOX, e->x0, e->y0, e->x0 + width, e->y1);
	line->look.centers = 1, line->measured = e->x1 - e->x0;
	node *n = add_node(line, TEXT, 0, 0, width, 0);
	n->look.ink = ink_of(e), n->look.size = e->size;
	free(n->text);
	n->text = copied(texts + e->text, (size_t)e->length);
}

enum { ACROSS = 1, ALONG = 2 };

/* Sets the edges of all that `n` shows inside. A node counts as half a pixel smaller
   on each side, for rounding, and a surface as two pixels, because it is up to that
   much larger than its shapes. Returns over which edges of `n` the inside reaches:
   `ACROSS` for the left or right edge, `ALONG` for the upper or lower edge. */
static int measure_inside(node *n) {
	for (size_t i = 0; i < n->kid_count; i++) {
		const node *k = n->kids[i];
		float x = k->look.x, y = k->look.y, slack = k->kind == SURFACE ? 2.0f : 0.5f;
		n->left = fminf(n->left, x + slack), n->right = fmaxf(n->right, x + k->measured - slack);
		n->top = fminf(n->top, y + slack), n->bottom = fmaxf(n->bottom, y + k->look.height - slack);
		if (k->look.cuts || k->look.centers) continue;
		n->left = fminf(n->left, x + k->left), n->right = fmaxf(n->right, x + k->right);
		n->top = fminf(n->top, y + k->top), n->bottom = fmaxf(n->bottom, y + k->bottom);
	}
	return (n->left < 0 || n->right > n->measured ? ACROSS : 0) | (n->top < 0 || n->bottom > n->look.height ? ALONG : 0);
}

static char *label_of(const tessera_entry *e, const char *texts) {
	const char *state = e->flags & FLAG_ON ? ", on" : e->flags & FLAG_OPTION ? ", off" : "";
	size_t length = (size_t)e->length;
	char *label = malloc(length + strlen(state) + 1);
	memcpy(label, texts + e->text, length);
	strcpy(label + length, state);
	return label;
}

typedef struct {
	tessera_entry *list;
	size_t count, list_room;
	char *texts;
	size_t bytes, text_room;
} picture;

static node *tree_of(const picture *p) {
	node *root = add_node(NULL, BOX, 0, 0, 0, 0), *at = root;
	size_t run_start = 0, run_end = 0;
	for (size_t i = 0; i < p->count; i++) {
		const tessera_entry *e = &p->list[i];
		switch (e->what) {
		case ENTRY_OPEN:
			at = add_node(at, BOX, e->x0, e->y0, e->x1, e->y1);
			at->look.opacity = e->r0, at->look.cuts = (e->flags & FLAG_CLIPS) != 0;
			break;
		case ENTRY_CLOSE: {
			node *done = at;
			at = at->parent;
			/* A box cuts only what tessera measured as too large for it. Cambrian's font
			   can be wider than tessera's, and a cut would take the end of a text that fits.
			   A box that cuts only above and below, such as a list that scrolls, gets the
			   room for a wider font that a line of text has. */
			int reach = measure_inside(done);
			if (!reach) done->look.cuts = 0;
			else if (reach == ALONG && done->look.cuts && !done->clicks) done->look.width = room_for(done->measured);
			if (!done->kid_count && !done->clicks) at->kid_count--, free_node(done);
			break;
		}
		case ENTRY_SHAPE:
			if (i >= run_end)
				for (run_start = run_end = i; run_end < p->count && p->list[run_end].what == ENTRY_SHAPE;) run_end++;
			add_entry_shape(at, e, run_end - run_start >= 64);
			break;
		case ENTRY_WORDS: add_words(at, e, p->texts); break;
		case ENTRY_CONTROL: {
			bool whole = at != root && !at->clicks && near(e->x0, 0) && near(e->y0, 0) && near(e->x1, at->look.width) && near(e->y1, at->look.height);
			node *n = whole ? at : add_node(at, BOX, e->x0, e->y0, e->x1, e->y1);
			n->role = BUTTON, n->clicks = 1;
			free(n->label);
			n->label = label_of(e, p->texts);
			break;
		}
		case ENTRY_FIELD: {
			/* The label follows the field. */
			const tessera_entry *label = &p->list[++i];
			if (!e->length && label->length) {
				tessera_entry hint = *e;
				hint.y0 += ((e->y1 - e->y0) - e->r0) / 2, hint.y1 = hint.y0 + e->r0;
				hint.alpha *= 0.45f, hint.text = label->text, hint.length = label->length;
				add_words(at, &hint, p->texts);
			}
			node *n = add_node(at, INPUT, e->x0, e->y0, e->x1, e->y1);
			n->look.ink = ink_of(e), n->look.size = e->size;
			free(n->text), free(n->label);
			n->text = copied(p->texts + e->text, (size_t)e->length);
			n->label = copied(p->texts + label->text, (size_t)label->length);
		}
		}
	}
	return root;
}

/* Marks the nodes that move on the way from the picture `first` to `last`. */
static void find_moves(const node *first, node *last) {
	if (first->kind != last->kind || first->kid_count != last->kid_count) return;
	const look *a = &first->look;
	look *b = &last->look;
	bool moved = !near(a->x, b->x) || !near(a->y, b->y);
	bool other = memcmp(&a->ground, &b->ground, 3 * sizeof(color)) || a->opacity != b->opacity || a->radius != b->radius;
	/* A node's margins take its size back, and Cambrian eases no margin. */
	if ((moved || other) && a->width == b->width && a->height == b->height) b->transition = 150;
	if (a->opacity < b->opacity) b->appear = 150;
	for (size_t i = 0; i < last->kid_count; i++) find_moves(first->kids[i], last->kids[i]);
}

/* ---- The tree that Cambrian shows ---- */

enum { ROOT = 1 };
static node *shown;
static int32_t next_id = ROOT + 1;
/* Whether a change waits for a commit. An empty commit would redraw the page. */
static bool waiting;

typedef struct {
	uint8_t kind;
	_Alignas(4) union {
		uint8_t flag;
		uint32_t count;
		float number;
		color color;
		struct { uint8_t unit; float value; } length;
		float edges[4];
		uint32_t rest[5];
	} as;
} style;
_Static_assert(sizeof(style) == 24, "the component model's layout");
enum {
	DIRECTION, WRAP, JUSTIFY, ALIGN, GAP, GROW, SHRINK, WIDTH, HEIGHT, MIN_WIDTH, MIN_HEIGHT, MAX_WIDTH, MAX_HEIGHT,
	PADDING, MARGIN, GROUND, BORDER_WIDTH, BORDER_COLOR, RADIUS, OPACITY, CURSOR, TEXT_COLOR, TEXT_SIZE, TEXT_WEIGHT,
	TEXT_ALIGN, TRANSITION, APPEAR, OFFSET_X, OFFSET_Y, CLIP, ROTATE, ANIMATION
};

/* A box lays its children out in a column. Each child takes its own height back
   with a negative margin, so every child starts at the box's corner, and its
   offsets put it in its place. */
static void send_style(const node *n) {
	style list[20];
	int count = 0;
	memset(list, 0, sizeof list);
	const look *l = &n->look;
#define ADD(what) (list[count].kind = (what), &list[count++].as)
	if (n == shown) {
		style *wide = &list[count++], *high = &list[count++];
		wide->kind = WIDTH, wide->as.length.unit = 1, wide->as.length.value = 1;
		high->kind = HEIGHT, high->as.length.unit = 1, high->as.length.value = 1;
		ADD(CURSOR)->flag = (uint8_t)l->cursor;
		ADD(DIRECTION)->flag = 1;
		ADD(CLIP)->flag = 1;
	} else if (n->parent->look.centers) {
		ADD(SHRINK)->number = 0;
		ADD(WIDTH)->length.value = l->width;
	} else {
		ADD(SHRINK)->number = 0;
		ADD(WIDTH)->length.value = l->width;
		ADD(HEIGHT)->length.value = l->height;
		ADD(MARGIN)->edges[2] = -l->height;
		ADD(OFFSET_X)->number = l->x;
		ADD(OFFSET_Y)->number = l->y;
	}
	if (n->kind == BOX && n != shown) {
		ADD(DIRECTION)->flag = !l->centers;
		ADD(ALIGN)->flag = l->centers ? 1 : 0;
		if (l->cuts) ADD(CLIP)->flag = 1;
	}
	if (l->ground.a) ADD(GROUND)->color = l->ground;
	if (l->border > 0) {
		ADD(BORDER_WIDTH)->number = l->border;
		ADD(BORDER_COLOR)->color = l->edge;
	}
	if (l->radius > 0) ADD(RADIUS)->number = l->radius;
	if (l->opacity < 1) ADD(OPACITY)->number = l->opacity;
	if (l->size > 0) {
		ADD(TEXT_COLOR)->color = l->ink;
		ADD(TEXT_SIZE)->number = l->size;
	}
	if (l->transition) ADD(TRANSITION)->count = (uint32_t)l->transition;
	if (l->appear) ADD(APPEAR)->count = (uint32_t)l->appear;
#undef ADD
	tree_set_style(n->id, AT(list), (address)count);
	waiting = true;
}

static void send_text(const node *n) {
	tree_set_text(n->id, AT(n->text), (address)strlen(n->text));
	waiting = true;
}

static void send_semantics(const node *n) {
	tree_set_semantics(n->id, n->role, n->label[0] != 0, AT(n->label), (address)strlen(n->label));
	waiting = true;
}

static void send_drawing(const node *n) {
	command_count = segment_count = 0;
	for (size_t i = 0; i < n->shape_count;) {
		if (n->shapes[i].shape == STRIP) i += add_strips(&n->shapes[i], n->shape_count - i);
		else add_shape(&n->shapes[i++]);
	}
	for (size_t i = 0; i < command_count; i++)
		if (commands[i].kind) commands[i].as.fill.segments = AT(segments + commands[i].as.fill.segments);
	tree_set_drawing(n->id, AT(commands), (address)command_count);
	waiting = true;
}

/* Measures the shapes of each surface from its corner, in steps of 1/64 pixel, so
   that a surface which moves keeps its drawing. */
static void settle(node *n) {
#define STEP(v, from) (v = roundf((v - (from)) * 64) / 64)
	for (size_t i = 0; i < n->shape_count; i++) {
		tessera_entry *e = &n->shapes[i];
		STEP(e->x0, n->look.x), STEP(e->x1, n->look.x), STEP(e->y0, n->look.y), STEP(e->y1, n->look.y);
		STEP(e->from_x, n->look.x), STEP(e->to_x, n->look.x), STEP(e->from_y, n->look.y), STEP(e->to_y, n->look.y);
	}
#undef STEP
	for (size_t i = 0; i < n->kid_count; i++) settle(n->kids[i]);
}

/* Creates `n` and its children, and puts `n` before the node `before`, or last. */
static void create(node *n, int32_t before) {
	n->id = next_id++;
	n->look.transition = 0;
	tree_create_node(n->id, n->kind);
	send_style(n);
	if (n->text[0]) send_text(n);
	if (n->role || n->label[0]) send_semantics(n);
	if (n->clicks) tree_listen(n->id, CLICK);
	if (n->kind == INPUT) tree_listen(n->id, TEXT_CHANGED);
	if (n->kind == SURFACE) send_drawing(n);
	if (before) tree_insert_before(n->parent->id, n->id, before);
	else tree_append_child(n->parent->id, n->id);
	for (size_t i = 0; i < n->kid_count; i++) create(n->kids[i], 0);
}

static void drop(const node *n) {
	tree_remove(n->id);
	waiting = true;
}

static void update(node *old, node *new) {
	new->id = old->id;
	look a = old->look, *b = &new->look;
	int32_t had = a.transition;
	a.transition = b->transition, a.appear = b->appear;
	/* A node that did not change keeps its transition, which may still run. */
	if (!memcmp(&a, b, sizeof a)) b->transition = had, b->appear = old->look.appear;
	else {
		b->appear = old->look.appear;
		send_style(new);
	}
	if (strcmp(old->text, new->text)) send_text(new);
	if (old->role != new->role || strcmp(old->label, new->label)) send_semantics(new);
	if (old->clicks != new->clicks) (new->clicks ? tree_listen : tree_unlisten)(new->id, CLICK), waiting = true;
	if (new->kind == SURFACE && (old->shape_count != new->shape_count || memcmp(old->shapes, new->shapes, new->shape_count * sizeof *new->shapes)))
		send_drawing(new);
	/* The children pair up in order. A text field pairs with the next text field,
	   whatever came or went before it, because a new node would lose the keyboard
	   focus and the caret. */
	size_t at = 0;
	for (size_t i = 0; i < new->kid_count; i++) {
		node *kid = new->kids[i];
		if (kid->kind == INPUT) {
			size_t next = at;
			while (next < old->kid_count && old->kids[next]->kind != INPUT) next++;
			if (next < old->kid_count)
				while (at < next) drop(old->kids[at++]);
		}
		node *was = at < old->kid_count ? old->kids[at] : NULL;
		if (was && was->kind == kid->kind) {
			update(was, kid);
			at++;
			continue;
		}
		create(kid, was ? was->id : 0);
		if (was && was->kind != INPUT) drop(was), at++;
	}
	while (at < old->kid_count) drop(old->kids[at++]);
}

/* ---- Frames ---- */

/* The state of the page is in the variables of this file, since an app has one. */
struct tessera_page { int unused; };
tessera_page tessera_cambrian;

static picture now, first;
static bool begun;

static bool same(const picture *p, zane_span entries, zane_bytes texts) {
	return p->count == entries.count && p->bytes == texts.size &&
		!memcmp(p->list, entries.data, entries.count * sizeof *p->list) && !memcmp(p->texts, texts.data, texts.size);
}

static void keep(picture *p, const void *list, size_t count, const void *texts, size_t bytes) {
	p->list = grown(p->list, &p->list_room, count + 1, sizeof *p->list);
	p->texts = grown(p->texts, &p->text_room, bytes + 1, 1);
	memcpy(p->list, list, count * sizeof *p->list);
	memcpy(p->texts, texts, bytes);
	p->count = count, p->bytes = bytes;
}

/* Takes the picture of one frame, and returns whether the frame before showed
   another. */
bool tessera_cambrian_frame(tessera_page *page, zane_span entries, zane_bytes texts) {
	(void)page;
	bool changed = !now.list || !same(&now, entries, texts);
	if (changed) keep(&now, entries.data, entries.count, texts.data, texts.size);
	if (!begun) keep(&first, now.list, now.count, now.texts, now.bytes);
	begun = true;
	return changed;
}

/* Shows the last picture. */
void tessera_cambrian_show(tessera_page *page, int32_t cursor) {
	(void)page;
	node *from = tree_of(&first), *to = tree_of(&now), *old = shown;
	begun = false;
	find_moves(from, to);
	free_node(from);
	settle(to);
	to->look.cursor = cursor;
	shown = to;
	update(old, to);
	free_node(old);
	if (waiting) tree_commit();
	waiting = false;
}

void tessera_cambrian_start(tessera_page *page, zane_bytes file) {
	uint8_t *kept = malloc(file.size);
	memcpy(kept, file.data, file.size);
	stbtt_InitFont(&font, kept, 0);
	(void)page;
	shown = add_node(NULL, BOX, 0, 0, 0, 0);
	shown->id = ROOT;
	tree_create_node(ROOT, BOX);
	send_style(shown);
	tree_append_child(0, ROOT);
	for (int kind = RESIZED; kind <= KEYS; kind++) tree_listen(ROOT, kind);
	tree_commit();
}

/* ---- Events ---- */

void *tessera_cambrian_new(void);
void tessera_cambrian_resized(void *app, double width, double height);
void tessera_cambrian_pointer(void *app, int32_t what, double x, double y);
void tessera_cambrian_pressed(void *app, double x, double y);
void tessera_cambrian_edited(void *app, double x, double y, zane_bytes typed);
void tessera_cambrian_key(void *app, int32_t code, int32_t held, zane_bytes typed);

static void *app;

static float number(int32_t bits) {
	float v;
	memcpy(&v, &bits, sizeof v);
	return v;
}

static node *found(node *n, int32_t id) {
	if (n->id == id) return n;
	for (size_t i = 0; i < n->kid_count; i++) {
		node *in = found(n->kids[i], id);
		if (in) return in;
	}
	return NULL;
}

/* The middle of `n` in the window. */
static void middle(const node *n, double *x, double *y) {
	*x = n->look.width / 2, *y = n->look.height / 2;
	for (; n; n = n->parent) *x += n->look.x, *y += n->look.y;
}

/* Whether a node in `n` that hears clicks covers both points. */
static bool clickable(const node *n, float ax, float ay, float bx, float by) {
	const look *l = &n->look;
	ax -= l->x, ay -= l->y, bx -= l->x, by -= l->y;
#define IN(x, y) (x >= 0 && y >= 0 && x < l->width && y < l->height)
	if (n->clicks && IN(ax, ay) && IN(bx, by)) return true;
#undef IN
	for (size_t i = 0; i < n->kid_count; i++)
		if (clickable(n->kids[i], ax, ay, bx, by)) return true;
	return false;
}

/* A click of the pointer comes as pointer events and as a `click`, before or after
   the release. The app hears the pointer events, so that `click` is dropped. */
static bool pointer_down, click_heard, click_due;
static float down_x, down_y;

static void on_click(int32_t id) {
	if (pointer_down) {
		click_heard = true;
		return;
	}
	if (click_due) {
		click_due = false;
		return;
	}
	node *n = found(shown, id);
	if (!n) return;
	double x, y;
	middle(n, &x, &y);
	tessera_cambrian_pressed(app, x, y);
}

static void on_pointer(int32_t kind, float x, float y) {
	click_due = false;
	if (kind == 3) pointer_down = true, click_heard = false, down_x = x, down_y = y;
	if (kind == 5) {
		pointer_down = false;
		click_due = !click_heard && clickable(shown, down_x, down_y, x, y);
	}
	tessera_cambrian_pointer(app, kind, x, y);
}

static void on_edit(int32_t id, char *text, size_t length) {
	node *n = found(shown, id);
	if (!n) return;
	double x, y;
	middle(n, &x, &y);
	free(n->text);
	n->text = copied(text, length);
	tessera_cambrian_edited(app, x, y, (zane_bytes){.data = (void *)text, .size = length});
}

static const struct { const char *name; int32_t code; } keys[] = {
	{"backspace", 8}, {"enter", 13}, {"escape", 27}, {"space", 32}, {"delete", 127},
	{"end", 1114112}, {"home", 1114113}, {"left", 1114114}, {"up", 1114115}, {"right", 1114116}, {"down", 1114117}};

/* The code point that the UTF-8 text `name` holds alone, or 0. */
static int32_t code_point(const char *name, size_t length) {
	if (!length || length > 4) return 0;
	const uint8_t *at = (const uint8_t *)name;
	if (length == 1) return at[0] < 0x80 ? at[0] : 0;
	/* The first byte of a code point of `length` bytes starts with that many 1 bits. */
	if (at[0] >> (7 - length) != (1 << (length + 1)) - 2) return 0;
	int32_t code = at[0] & ((1 << (7 - length)) - 1);
	for (size_t i = 1; i < length; i++) {
		if (at[i] >> 6 != 2) return 0;
		code = code << 6 | (at[i] & 63);
	}
	return code;
}

static void on_key(const char *name, size_t length, char *text, size_t text_length, int32_t held) {
	int32_t code = code_point(name, length);
	for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
		if (strlen(keys[i].name) == length && !memcmp(keys[i].name, name, length)) code = keys[i].code;
	bool types = text && text_length && (uint8_t)text[0] >= 32 && !(held & 10);
	if (!code && !types) return;
	tessera_cambrian_key(app, code, held, (zane_bytes){.data = (void *)(types ? text : ""), .size = types ? text_length : 0});
}

__attribute__((export_name("init"))) void app_init(address url, address size) {
	app = tessera_cambrian_new();
	/* The address of an empty string names no memory to free. */
	if (size) free((void *)(uintptr_t)url);
}

/* `kind` is the event's case: 0 a click, 1 a text, 2 a size, 3 to 5 the pointer
   down, moved and up, 6 the wheel, 7 a key. */
__attribute__((export_name("on-event"))) void app_event(int32_t id, int32_t kind, int32_t a, int32_t b, int32_t c, int32_t d, int32_t e,
	int32_t shift, int32_t control, int32_t alt, int32_t command) {
	if (kind == 0) on_click(id);
	if (kind == 1) {
		on_edit(id, (char *)(uintptr_t)a, (address)b);
		if (b) free((void *)(uintptr_t)a);
	}
	if (kind == 2) tessera_cambrian_resized(app, number(a), number(b));
	if (kind >= 3 && kind <= 5) on_pointer(kind, number(a), number(b));
	if (kind == 6) tessera_cambrian_pointer(app, kind, number(a), number(b));
	if (kind == 7) {
		char *text = c ? (char *)(uintptr_t)d : NULL;
		on_key((char *)(uintptr_t)a, (address)b, text, (address)e, shift | control << 1 | alt << 2 | command << 3);
		if (b) free((void *)(uintptr_t)a);
		if (c && e) free(text);
	}
}

__attribute__((export_name("on-response")))
void app_response(int32_t id, int32_t failed, int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) {
	(void)id, (void)failed, (void)a, (void)b, (void)c, (void)d, (void)e;
}
