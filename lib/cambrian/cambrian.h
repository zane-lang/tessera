#include <stdbool.h>
#include <zane_ffi.h>

/* One entry of a drawing, as `_Entry` in pictures.zn. `what` is one of the
   constants below. A text is `length` bytes from `text` in the bytes that come
   with the entries. */
typedef struct {
	float x0, y0, x1, y1, r0, r1, r2, r3;
	float red, green, blue, alpha, last_red, last_green, last_blue, last_alpha;
	float stroke, blur, size;
	float from_x, from_y, to_x, to_y; /* a gradient's ends */
	int32_t what, shape, style, glyph, text, length, flags;
} tessera_entry;

enum { ENTRY_OPEN = 1, ENTRY_CLOSE, ENTRY_SHAPE, ENTRY_WORDS, ENTRY_CONTROL, ENTRY_FIELD };
enum { FLAG_ON = 1, FLAG_CLIPS = 2, FLAG_OPTION = 4 };

/* The page of the app in Cambrian. An app has one. */
typedef struct tessera_page tessera_page;
extern tessera_page tessera_cambrian;

/* Creates the page's first node. `font` is the file of the font of turned texts. */
void tessera_cambrian_start(tessera_page *page, zane_bytes font);
/* Takes the picture of one frame, and returns whether the frame before showed
   another. */
bool tessera_cambrian_frame(tessera_page *page, zane_span entries, zane_bytes texts);
/* Shows the last picture. */
void tessera_cambrian_show(tessera_page *page, int32_t cursor);
