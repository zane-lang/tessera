/* A view of pugl and the renderer that draws into it. */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pugl/pugl.h>
#include <pugl/stub.h>

#include "view.h"

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#else
#  include <unistd.h>
#endif
#if defined(__APPLE__)
/* The archive libpugl-macos-ARCH.a adds these to pugl: a backend whose view
   draws through a Metal layer, and that layer (native/metal.h). */
const PuglBackend *tessera_metal_backend(void);
void *tessera_metal_layer(const PuglView *view);
#endif

/* The logical pixels one line of scrolling covers. */
#define LINE_HEIGHT 48.0

/* `kind` of `tessera_event`. */
enum { MOTION = 1, PRESS, RELEASE, WHEEL, KEY_DOWN, KEY_UP, TEXT, PASTE, MODIFIERS, DROP, PICKED };

/* `modifiers` of `tessera_event`. */
enum { SHIFT = 1, CONTROL = 2, ALT = 4, COMMAND = 8, SHORTCUT = 16 };

/* A press this many seconds after the press before it, and this many logical pixels
   from it, counts as one more click. */
#define CLICK_TIME 0.5
#define CLICK_DISTANCE 4.0

static void add_event(tessera_view *v, int32_t kind, int32_t code, double x, double y) {
  if (v->event_count == v->event_capacity) {
    v->event_capacity = v->event_capacity * 2 + 64;
    tessera_event *grown = realloc(v->events, v->event_capacity * sizeof *grown);
    if (grown == NULL) abort();
    v->events = grown;
  }
  int32_t count = kind == PRESS || kind == RELEASE ? v->pressed_clicks[code] : 0;
  v->events[v->event_count++] = (tessera_event){kind, code, v->modifiers, count, x, y};
}

/* Records the modifier keys of `state`, a set of `PuglMod`, and adds an event
   when they changed. */
static void set_modifiers(tessera_view *v, uint32_t state) {
#if defined(__APPLE__)
  const uint32_t shortcut = PUGL_MOD_SUPER;
#else
  const uint32_t shortcut = PUGL_MOD_CTRL;
#endif
  int32_t now = (state & PUGL_MOD_SHIFT ? SHIFT : 0) | (state & PUGL_MOD_CTRL ? CONTROL : 0) | (state & PUGL_MOD_ALT ? ALT : 0) |
                (state & PUGL_MOD_SUPER ? COMMAND : 0) | (state & shortcut ? SHORTCUT : 0);
  if (now == v->modifiers) return;
  v->modifiers = now;
  add_event(v, MODIFIERS, 0, 0, 0);
}

/* The state after a key event. X11 reports the state before the event, so
   the event of a modifier key itself lacks its own change. A modifier stays
   while its key at the other side of the keyboard is down. */
static uint32_t state_after(tessera_view *v, const PuglKeyEvent *event) {
  static const struct {
    uint32_t left, right, modifier;
  } keys[] = {{PUGL_KEY_SHIFT_L, PUGL_KEY_SHIFT_R, PUGL_MOD_SHIFT},
              {PUGL_KEY_CTRL_L, PUGL_KEY_CTRL_R, PUGL_MOD_CTRL},
              {PUGL_KEY_ALT_L, PUGL_KEY_ALT_R, PUGL_MOD_ALT},
              {PUGL_KEY_SUPER_L, PUGL_KEY_SUPER_R, PUGL_MOD_SUPER}};
  for (int i = 0; i < 4; i++) {
    if (event->key != keys[i].left && event->key != keys[i].right) continue;
    uint32_t own = 1u << (2 * i + (event->key == keys[i].right)), both = 3u << (2 * i);
    v->held = event->type == PUGL_KEY_PRESS ? v->held | own : v->held & ~own;
    return v->held & both ? event->state | keys[i].modifier : event->state & ~keys[i].modifier;
  }
  return event->state;
}

static void count_click(tessera_view *v, int32_t button, double x, double y, double time) {
  bool again = button == v->pressed_button && time - v->pressed_at <= CLICK_TIME && fabs(x - v->pressed_x) <= CLICK_DISTANCE &&
               fabs(y - v->pressed_y) <= CLICK_DISTANCE;
  v->clicks = again ? v->clicks + 1 : 1;
  v->pressed_button = button;
  v->pressed_clicks[button] = v->clicks;
  v->pressed_at = time;
  v->pressed_x = x;
  v->pressed_y = y;
}

#if !defined(_WIN32)
/* Removes the host from the URIs of `text` that name this computer, as some
   programs on Linux write it, and leaves the lines of other hosts out: a path
   reaches no file there. Returns the new size. */
static size_t keep_local(char *text, size_t size) {
  char own[256] = "";
  gethostname(own, sizeof own - 1);
  size_t kept = 0;
  for (size_t line = 0, next; line < size; line = next) {
    char *end = memchr(text + line, '\n', size - line);
    next = end != NULL ? (size_t)(end - text) + 1 : size;
    size_t length = next - line, scheme = strlen("file://"), host = 0;
    if (length < scheme || memcmp(text + line, "file://", scheme) != 0) continue;
    while (scheme + host < length && text[line + scheme + host] != '/') host++;
    const char *name = text + line + scheme;
    bool local = host == 0 || (host == strlen("localhost") && memcmp(name, "localhost", host) == 0) ||
                 (host == strlen(own) && memcmp(name, own, host) == 0);
    if (!local) continue;
    memmove(text + kept, "file://", scheme);
    memmove(text + kept + scheme, name + host, length - scheme - host);
    kept += length - host;
  }
  return kept;
}
#endif

/* The type of dropped files: one URI per line. */
#define FILES "text/uri-list"

/* Accepts plain text from the clipboard, and files that the user drags. */
static void accept(tessera_view *v, const PuglDataOfferEvent *offer) {
  const char *wanted = offer->clipboard == PUGL_CLIPBOARD_DRAG ? FILES : "text/plain";
  if (offer->clipboard == PUGL_CLIPBOARD_DRAG) {
    v->drag_x = offer->x;
    v->drag_y = offer->y;
  }
  uint32_t count = puglGetNumClipboardTypes(v->view, offer->clipboard);
  for (uint32_t i = 0; i < count; i++) {
    const char *type = puglGetClipboardType(v->view, offer->clipboard, i);
    if (type == NULL || strcmp(type, wanted) != 0) continue;
    puglAcceptOffer(v->view, offer, i, PUGL_DATA_ACTION_COPY, 0, 0, 0, 0);
    return;
  }
}

static void take(tessera_view *v, const PuglDataEvent *data) {
  bool dropped = data->clipboard == PUGL_CLIPBOARD_DRAG;
  size_t size = 0;
  const char *text = puglGetClipboard(v->view, data->clipboard, data->typeIndex, &size);
  /* Some systems count the 0 that ends the text. */
  while (text != NULL && size > 0 && text[size - 1] == 0) size--;
  if (text == NULL || size == 0) return;
  tessera_received *received = calloc(1, sizeof *received);
  char *copy = malloc(size);
  if (received == NULL || copy == NULL) abort();
  memcpy(copy, text, size);
#if !defined(_WIN32)
  if (dropped) size = keep_local(copy, size);
#endif
  *received = (tessera_received){copy, size, NULL};
  tessera_received **last = dropped ? &v->dropped : &v->pasted;
  while (*last != NULL) last = &(*last)->next;
  *last = received;
  double x = data->x, y = data->y;
#if !defined(_WIN32) && !defined(__APPLE__)
  /* On X11, pugl reports the position only while the user drags. */
  x = v->drag_x;
  y = v->drag_y;
#endif
  if (dropped)
    add_event(v, DROP, 0, x / v->scale, y / v->scale);
  else
    add_event(v, PASTE, 0, 0, 0);
}

static zane_bytes copy_bytes(const char *text, size_t size) {
  zane_bytes out = {0, size};
  if (size == 0) return out;
  uint8_t *bytes = zane_bytes_alloc(size);
  memcpy(bytes, text, size);
  out.data = bytes;
  return out;
}

static void drop_first(tessera_received **list) {
  tessera_received *first = *list;
  *list = first->next;
  free(first->bytes);
  free(first);
}

static zane_bytes take_first(tessera_received **list) {
  if (*list == NULL) return copy_bytes("", 0);
  zane_bytes out = copy_bytes((*list)->bytes, (*list)->size);
  drop_first(list);
  return out;
}

zane_bytes tessera_view_pasted(tessera_view *v) { return take_first(&v->pasted); }
zane_bytes tessera_view_dropped(tessera_view *v) { return take_first(&v->dropped); }

zane_bytes tessera_view_picked(const tessera_view *v) {
  return copy_bytes(v->picked.text, v->picked.text != NULL ? strlen(v->picked.text) : 0);
}

static char *text_of(zane_bytes bytes) {
  char *text = calloc(bytes.size + 1, 1);
  if (text == NULL) abort();
  if (bytes.size > 0) memcpy(text, bytes.data, bytes.size);
  return text;
}

void tessera_view_ask(tessera_view *v, int32_t action, zane_bytes title, zane_bytes name, zane_bytes folder, zane_bytes filters) {
  if (v->view == NULL || v->dialog != NULL) return;
  tessera_query query = {action, text_of(title), text_of(name), text_of(folder), text_of(filters)};
  v->dialog = tessera_dialog_new(v->world, v->view, &query);
  free(query.title);
  free(query.name);
  free(query.folder);
  free(query.filters);
}

/* Puts the copied text on the clipboard. On Windows another program may hold the
   clipboard for a moment, and a text that the user cut is nowhere else, so the
   view keeps the text until this works. */
static void offer_copied(tessera_view *v) {
  if (v->copied == NULL || v->view == NULL) return;
  if (puglSetClipboard(v->view, PUGL_CLIPBOARD_GENERAL, "text/plain", v->copied, v->copied_size) != PUGL_SUCCESS) return;
  free(v->copied);
  v->copied = NULL;
}

void tessera_view_poll(tessera_view *v) {
  tessera_answer answer;
  offer_copied(v);
  if (v->dialog == NULL || !tessera_dialog_poll(v->dialog, &answer)) return;
  tessera_dialog_free(v->dialog);
  v->dialog = NULL;
  free(v->picked.text);
  v->picked = answer;
  add_event(v, PICKED, answer.failed ? 1 : 0, 0, 0);
}

void tessera_view_respond(tessera_view *v, int32_t cursor, bool copied, zane_bytes text, bool paste) {
  /* The numbers of `Cursor`. */
  static const PuglCursor shapes[] = {PUGL_CURSOR_ARROW, PUGL_CURSOR_CARET,      PUGL_CURSOR_CROSSHAIR, PUGL_CURSOR_HAND,
                                      PUGL_CURSOR_NO,    PUGL_CURSOR_LEFT_RIGHT, PUGL_CURSOR_UP_DOWN,   PUGL_CURSOR_ALL_SCROLL,
                                      PUGL_CURSOR_UP_LEFT_DOWN_RIGHT, PUGL_CURSOR_UP_RIGHT_DOWN_LEFT};
  if (v->view == NULL) return;
  if (cursor != v->cursor && cursor >= 0 && (size_t)cursor < sizeof shapes / sizeof *shapes) {
    puglSetCursor(v->view, shapes[cursor]);
    v->cursor = cursor;
  }
  if (copied) {
    /* pugl's code for macOS reads the text up to a 0 byte. */
    free(v->copied);
    v->copied = text_of(text);
    v->copied_size = text.size;
    offer_copied(v);
  }
  if (paste) puglPaste(v->view);
}

/* The code of a pugl key in `KeyPress`. A key that types a character has the
   character's code point. pugl numbers the others from U+E000, inside
   Unicode's private use area; they move past the last code point, so that
   the keys input.zn names begin at 1114112 with End. The keys before End
   follow the last pugl key. */
static int32_t key_code(uint32_t key) {
  if (key < PUGL_KEY_F1 || key > PUGL_KEY_PAD_DIVIDE) return (int32_t)key;
  if (key >= PUGL_KEY_END) return (int32_t)(key - PUGL_KEY_END) + 1114112;
  return (int32_t)(key - PUGL_KEY_F1) + 1114112 + 256;
}

/* The number of a pugl mouse button in `MouseButton`, which are equal but for
   the start, or 0 for a button Zane has no name for. */
static int32_t button_number(uint32_t button) { return button <= 2 ? (int32_t)button + 1 : 0; }

bool tessera_view_is_waiting(const tessera_view *v) { return v->dialog != NULL || v->copied != NULL; }

bool tessera_view_event(tessera_view *v, const PuglEvent *event) {
  uint32_t width = v->width, height = v->height;
  double scale = v->scale;
  switch (event->type) {
    case PUGL_CONFIGURE:
      v->scale = v->host_scale > 0.0 ? v->host_scale : event->configure.scale > 0.0 ? event->configure.scale : 1.0;
      if (v->gpu != NULL && (event->configure.width != v->width || event->configure.height != v->height))
        tessera_gpu_resize(v->gpu, event->configure.width, event->configure.height);
      v->width = event->configure.width;
      v->height = event->configure.height;
      break;
    case PUGL_MOTION:
      set_modifiers(v, event->motion.state);
      add_event(v, MOTION, 0, event->motion.x / v->scale, event->motion.y / v->scale);
      break;
    case PUGL_BUTTON_PRESS:
    case PUGL_BUTTON_RELEASE:
      if (event->type == PUGL_BUTTON_PRESS) puglGrabFocus(v->view);
      set_modifiers(v, event->button.state);
      if (event->type == PUGL_BUTTON_PRESS)
        count_click(v, button_number(event->button.button), event->button.x / v->scale, event->button.y / v->scale, event->button.time);
      if (button_number(event->button.button) != 0)
        add_event(v, event->type == PUGL_BUTTON_PRESS ? PRESS : RELEASE, button_number(event->button.button), event->button.x / v->scale,
                  event->button.y / v->scale);
      break;
    case PUGL_SCROLL:
      set_modifiers(v, event->scroll.state);
      /* pugl counts up as positive, and `Event.wheel` down. */
      add_event(v, WHEEL, 0, event->scroll.dx * LINE_HEIGHT, -event->scroll.dy * LINE_HEIGHT);
      break;
    case PUGL_KEY_PRESS:
    case PUGL_KEY_RELEASE:
      set_modifiers(v, state_after(v, &event->key));
      if (event->key.key != 0) add_event(v, event->type == PUGL_KEY_PRESS ? KEY_DOWN : KEY_UP, key_code(event->key.key), 0, 0);
      break;
    case PUGL_TEXT:
      /* Enter, Backspace and other control characters are keys, not text. */
      if (event->text.character >= 32 && event->text.character != 127) add_event(v, TEXT, (int32_t)event->text.character, 0, 0);
      break;
    case PUGL_FOCUS_OUT:
      /* The keys the user lets go of now reach another window. */
      v->held = 0;
      set_modifiers(v, 0);
      break;
    case PUGL_DATA_OFFER:
      accept(v, &event->offer);
      break;
    case PUGL_DATA:
      take(v, &event->data);
      break;
    default:
      break;
  }
  bool lost = event->type == PUGL_EXPOSE || v->width != width || v->height != height || v->scale != scale;
  if (lost) v->stale = true;
  return lost;
}

bool tessera_view_shows(tessera_view *v, zane_span quads) {
  size_t size = quads.count * sizeof(tessera_quad);
  /* A quad has no padding, so equal quads have equal bytes. */
  if (!v->stale && v->shown_count == quads.count && (size == 0 || memcmp(v->shown, quads.data, size) == 0)) return true;
  if (quads.count > v->shown_capacity) {
    free(v->shown);
    v->shown_capacity = quads.count * 2;
    v->shown = malloc(v->shown_capacity * sizeof(tessera_quad));
    if (v->shown == NULL) abort();
  }
  if (size > 0) memcpy(v->shown, quads.data, size);
  v->shown_count = quads.count;
  return false;
}

bool tessera_view_connect(tessera_view *v, PuglWorldType type, void *handle, PuglEventFunc on_event, char *error) {
  v->world = puglNewWorld(type, 0);
  if (v->world == NULL) {
    snprintf(error, TESSERA_ERROR, "the window system gives no windows; on Linux a window needs an X11 display");
    return false;
  }
  char name[32] = "tessera";
  /* Windows can look a window class up by its name alone, and each plugin of
     a process holds its own copy of pugl. The address of a global differs
     between them, so no plugin's window runs the code of another. */
  if (type == PUGL_MODULE) snprintf(name, sizeof name, "tessera-%p", (void *)&tessera_desktop);
  puglSetWorldString(v->world, PUGL_CLASS_NAME, name);
  v->view = puglNewView(v->world);
  if (v->view == NULL) {
    snprintf(error, TESSERA_ERROR, "the window system gives no view");
    return false;
  }
  puglSetHandle(v->view, handle);
#if defined(__APPLE__)
  puglSetBackend(v->view, tessera_metal_backend());
#else
  puglSetBackend(v->view, puglStubBackend());
#endif
  puglSetEventFunc(v->view, on_event);
  puglSetViewHint(v->view, PUGL_RESIZABLE, 1);
  puglSetViewHint(v->view, PUGL_ACCEPT_DROP, 1);
  double scale = v->host_scale > 0.0 ? v->host_scale : puglGetScaleFactor(v->view);
  v->scale = scale > 0.0 ? scale : 1.0;
  return true;
}

static bool open_gpu(tessera_view *v, tessera_windows *windows, bool paced, char *error) {
#if defined(_WIN32)
  WGPUSurfaceSourceWindowsHWND source = WGPU_SURFACE_SOURCE_WINDOWS_HWND_INIT;
  source.hinstance = GetModuleHandleW(NULL);
  source.hwnd = (void *)puglGetNativeView(v->view);
#elif defined(__APPLE__)
  WGPUSurfaceSourceMetalLayer source = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;
  source.layer = tessera_metal_layer(v->view);
#else
  WGPUSurfaceSourceXlibWindow source = WGPU_SURFACE_SOURCE_XLIB_WINDOW_INIT;
  source.display = puglGetNativeWorld(v->world);
  source.window = puglGetNativeView(v->view);
#endif
  v->gpu = tessera_gpu_new(windows, &source.chain, paced, error);
  if (v->gpu == NULL) return false;
  if (v->width > 0) tessera_gpu_resize(v->gpu, v->width, v->height);
  return true;
}

PuglSpan tessera_view_span(const tessera_view *v, double size) {
  double pixels = round(size * v->scale);
  return (PuglSpan)(!(pixels >= 1.0) ? 1.0 : pixels > 8192.0 ? 8192.0 : pixels);
}

bool tessera_view_open(tessera_view *v, tessera_windows *windows, double width, double height, bool paced, char *error) {
  puglSetSizeHint(v->view, PUGL_DEFAULT_SIZE, tessera_view_span(v, width), tessera_view_span(v, height));
  PuglStatus status = puglRealize(v->view);
  if (status != PUGL_SUCCESS) {
    snprintf(error, TESSERA_ERROR, "the window cannot open: %s", puglStrerror(status));
    return false;
  }
  v->stale = true;
  return open_gpu(v, windows, paced, error);
}

void tessera_view_close(tessera_view *v) {
  if (v->dialog != NULL) tessera_dialog_free(v->dialog);
  tessera_gpu_free(v->gpu);
  if (v->view != NULL) puglFreeView(v->view);
  if (v->world != NULL) puglFreeWorld(v->world);
  free(v->events);
  free(v->shown);
  while (v->pasted != NULL) drop_first(&v->pasted);
  while (v->dropped != NULL) drop_first(&v->dropped);
  free(v->picked.text);
  free(v->copied);
  *v = (tessera_view){.scale = 1.0, .host_scale = v->host_scale};
}

zane_bytes tessera_reason(const char *text) { return copy_bytes(text, strlen(text)); }
