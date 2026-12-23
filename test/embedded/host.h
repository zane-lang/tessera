#include <stdbool.h>

#include <zane_ffi.h>

/* The windows of a host, on an X11 connection of the host's own. */
typedef struct test_host { void *display; } test_host;
extern test_host test_windows;

/* Opens a window of the host with `width` by `height` pixels and returns its
   number, or 0 without a display. */
int64_t test_open(test_host *host, int32_t width, int32_t height);
/* Puts `window` above the others, since each opens at the same place. */
void test_raise(test_host *host, int64_t window);
void test_destroy(test_host *host, int64_t window);

/* The view that the program embedded in `window`, or 0. */
int64_t test_child(test_host *host, int64_t window);

/* Sends `view` the pointer's motion to (x, y), then the press, or the release,
   of its left button there. */
void test_move(test_host *host, int64_t view, int32_t x, int32_t y);
void test_button(test_host *host, int64_t view, int32_t x, int32_t y, bool down);

/* Sends `view` the press of the key that types `a` without a modifier. */
void test_key(test_host *host, int64_t view);

/* Sends `view` the press or the release of a Control key. `held` is whether one
   was down before. */
void test_control(test_host *host, int64_t view, bool right, bool down, bool held);

/* Drags files over `view` at (x, y) as another program does, and with `drop`
   lets go of them there. `test_offer` answers the view's request for the
   files with `uris`. */
void test_drag(test_host *host, int64_t view, int32_t x, int32_t y, bool drop);
void test_offer(test_host *host, zane_bytes uris);

/* Fills `view` with green, of which the window system sends the view no event. */
void test_paint(test_host *host, int64_t view);

/* Reports to `view` that the window system lost its picture. */
void test_expose(test_host *host, int64_t view);

bool test_visible(test_host *host, int64_t view);
int32_t test_width(test_host *host, int64_t view);

/* What `window` shows, four bytes per pixel, or nothing when the window is
   smaller. */
zane_bytes test_pixels(test_host *host, int64_t window, int32_t width, int32_t height);

/* Lets the other clients of the display work for a moment. */
void test_wait(test_host *host);

/* A desktop portal that the checks play (portal.c). `test_portal_start`
   starts a session bus with the portal on it, and returns whether both run. */
bool test_portal_start(test_host *host);

/* The values of a request for a file dialog that arrived since the last call,
   or nothing. */
zane_bytes test_portal_asked(test_host *host);

/* Answers the last request with the portal's number `response` and one URI per
   line of `uri`. */
void test_portal_answer(test_host *host, int32_t response, zane_bytes uri);

/* Ends the portal alone, and with `test_portal_stop` the bus too. */
void test_portal_leave(test_host *host);
void test_portal_stop(test_host *host);
