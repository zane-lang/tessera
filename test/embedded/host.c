#include "host.h"

#if defined(__linux__)

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <time.h>

test_host test_windows;

int64_t test_open(test_host *host, int32_t width, int32_t height) {
  if (host->display == NULL) host->display = XOpenDisplay(NULL);
  Display *d = host->display;
  if (d == NULL) return 0;
  /* A window manager would place the window; the test needs it at once. */
  XSetWindowAttributes a = {.override_redirect = True, .background_pixel = 0xff00ff};
  Window w = XCreateWindow(d, DefaultRootWindow(d), 0, 0, (unsigned)width, (unsigned)height, 0, CopyFromParent, InputOutput, CopyFromParent,
                           CWOverrideRedirect | CWBackPixel, &a);
  XMapRaised(d, w);
  XSync(d, False);
  return (int64_t)w;
}

void test_raise(test_host *host, int64_t window) {
  XRaiseWindow(host->display, (Window)window);
  XSync(host->display, False);
}

void test_destroy(test_host *host, int64_t window) {
  XDestroyWindow(host->display, (Window)window);
  XSync(host->display, False);
}

int64_t test_child(test_host *host, int64_t window) {
  Window root, parent, *children = NULL, child = 0;
  unsigned count = 0;
  if (XQueryTree(host->display, (Window)window, &root, &parent, &children, &count) && count > 0) child = children[count - 1];
  if (children != NULL) XFree(children);
  return (int64_t)child;
}

void test_move(test_host *host, int64_t view, int32_t x, int32_t y) {
  XEvent e = {.xmotion = {.type = MotionNotify, .window = (Window)view, .x = x, .y = y, .same_screen = True}};
  XSendEvent(host->display, (Window)view, False, 0, &e);
  XSync(host->display, False);
}

void test_button(test_host *host, int64_t view, int32_t x, int32_t y, bool down) {
  XEvent e = {.xbutton = {.type = down ? ButtonPress : ButtonRelease, .window = (Window)view, .x = x, .y = y, .button = 1, .same_screen = True}};
  XSendEvent(host->display, (Window)view, False, 0, &e);
  XSync(host->display, False);
}

void test_key(test_host *host, int64_t view) {
  KeyCode code = XKeysymToKeycode(host->display, XK_a);
  XEvent e = {.xkey = {.type = KeyPress, .window = (Window)view, .keycode = code, .same_screen = True}};
  XSendEvent(host->display, (Window)view, False, 0, &e);
  XSync(host->display, False);
}

void test_control(test_host *host, int64_t view, bool down) {
  KeyCode code = XKeysymToKeycode(host->display, XK_Control_L);
  /* X11 reports the modifier keys held before the event. */
  XEvent e = {.xkey = {.type = down ? KeyPress : KeyRelease, .window = (Window)view, .keycode = code, .state = down ? 0 : ControlMask, .same_screen = True}};
  XSendEvent(host->display, (Window)view, False, 0, &e);
  XSync(host->display, False);
}

bool test_visible(test_host *host, int64_t view) {
  XWindowAttributes a;
  return XGetWindowAttributes(host->display, (Window)view, &a) && a.map_state == IsViewable;
}

int32_t test_width(test_host *host, int64_t view) {
  XWindowAttributes a;
  return XGetWindowAttributes(host->display, (Window)view, &a) ? a.width : 0;
}

zane_bytes test_pixels(test_host *host, int64_t window, int32_t width, int32_t height) {
  zane_bytes out = {NULL, 0};
  XWindowAttributes a;
  if (!XGetWindowAttributes(host->display, (Window)window, &a) || a.width < width || a.height < height) return out;
  XImage *image = XGetImage(host->display, (Window)window, 0, 0, (unsigned)width, (unsigned)height, AllPlanes, ZPixmap);
  if (image == NULL) return out;
  out.size = (size_t)width * (size_t)height * 4;
  uint8_t *to = zane_bytes_alloc(out.size);
  out.data = to;
  for (int y = 0; y < height; y++)
    for (int x = 0; x < width; x++, to += 4) {
      unsigned long p = XGetPixel(image, x, y);
      to[0] = (uint8_t)(p >> 16);
      to[1] = (uint8_t)(p >> 8);
      to[2] = (uint8_t)p;
      to[3] = 255;
    }
  XDestroyImage(image);
  return out;
}

void test_wait(test_host *host) {
  (void)host;
  nanosleep(&(struct timespec){.tv_nsec = 10000000}, NULL);
}

#endif
