/* The system's file dialog: the desktop portal on Linux, the common item dialog
   on Windows, and NSOpenPanel and NSSavePanel on macOS. */

#include "dialog.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A text that grows. */
typedef struct {
  char *text;
  size_t size;
} buffer;

static void append(buffer *b, const char *text, size_t size) {
  char *grown = realloc(b->text, b->size + size + 1);
  if (grown == NULL) abort();
  if (size > 0) memcpy(grown + b->size, text, size);
  b->text = grown;
  b->size += size;
  grown[b->size] = 0;
}

static void append_text(buffer *b, const char *text) { append(b, text, strlen(text)); }

static char *copy_text(const char *text) {
  buffer b = {0};
  append_text(&b, text);
  return b.text;
}

/* Splits the text at `*rest` at the next `end`, and moves `*rest` past it.
   Returns NULL at the end of the text. */
static char *next_part(char **rest, char end) {
  char *part = *rest;
  if (part == NULL || *part == 0) return NULL;
  char *stop = strchr(part, end);
  if (stop != NULL) *stop++ = 0;
  *rest = stop;
  return part;
}

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <shobjidl.h>

/* The dialog runs its own event loop, so it gets a thread, and the frames go
   on. The thread writes `answer`, and the view reads it after the thread's
   end. */
struct tessera_dialog {
  HANDLE thread;
  DWORD thread_id;
  HWND owner;
  int action;
  WCHAR *title, *name, *folder;
  char *filters;
  tessera_answer answer;
};

static WCHAR *wide(const char *text) {
  int size = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
  WCHAR *out = calloc((size_t)size + 1, sizeof *out);
  if (out == NULL) abort();
  MultiByteToWideChar(CP_UTF8, 0, text, -1, out, size);
  return out;
}

/* Adds the URI of `path` as a line: `file:///C:/...`, or `file://server/...` for a
   path on a network. */
static void append_path(buffer *b, const WCHAR *path) {
  int size = WideCharToMultiByte(CP_UTF8, 0, path, -1, NULL, 0, NULL, NULL);
  char *text = calloc((size_t)size + 1, 1);
  if (text == NULL) abort();
  WideCharToMultiByte(CP_UTF8, 0, path, -1, text, size, NULL, NULL);
  if (b->size > 0) append_text(b, "\n");
  append_text(b, text[0] == '\\' ? "file:" : "file:///");
  for (const char *c = text; *c != 0; c++) {
    if (*c == '%')
      append_text(b, "%25");
    else if (*c == '\\')
      append_text(b, "/");
    else
      append(b, c, 1);
  }
  free(text);
}

static void append_item(buffer *b, IShellItem *item) {
  WCHAR *path = NULL;
  if (FAILED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path))) return;
  append_path(b, path);
  CoTaskMemFree(path);
}

/* `*.wav;*.aif` for the endings in `rest`, or `*.*` for none. */
static WCHAR *pattern(char *rest) {
  buffer b = {0};
  for (char *ending; (ending = next_part(&rest, '\t')) != NULL;) {
    if (b.size > 0) append_text(&b, ";");
    append_text(&b, "*");
    append_text(&b, ending);
  }
  WCHAR *out = wide(b.size > 0 ? b.text : "*.*");
  free(b.text);
  return out;
}

static void set_filters(IFileDialog *dialog, const tessera_dialog *d) {
  size_t count = 0, room = 1;
  for (const char *c = d->filters; *c != 0; c++) room += *c == '\n';
  COMDLG_FILTERSPEC *types = calloc(room, sizeof *types);
  char *text = copy_text(d->filters), *rest = text;
  if (types == NULL) abort();
  for (char *line; count < room && (line = next_part(&rest, '\n')) != NULL; count++) {
    char *endings = line;
    char *name = next_part(&endings, '\t');
    /* The first type's ending goes to a name that the user types without one. */
    if (count == 0 && d->action == SAVE_FILE && endings != NULL && endings[0] == '.') {
      size_t size = strcspn(endings + 1, "\t");
      buffer b = {0};
      append(&b, endings + 1, size);
      WCHAR *ending = wide(b.text);
      IFileDialog_SetDefaultExtension(dialog, ending);
      free(ending);
      free(b.text);
    }
    types[count].pszName = wide(name != NULL ? name : "");
    types[count].pszSpec = pattern(endings);
  }
  if (count > 0) IFileDialog_SetFileTypes(dialog, (UINT)count, types);
  for (size_t i = 0; i < count; i++) {
    free((void *)types[i].pszName);
    free((void *)types[i].pszSpec);
  }
  free(types);
  free(text);
}

static HRESULT show(tessera_dialog *d, IFileDialog *dialog, buffer *paths) {
  DWORD options = 0;
  IFileDialog_GetOptions(dialog, &options);
  options |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
  if (d->action == OPEN_FILES) options |= FOS_ALLOWMULTISELECT;
  if (d->action == OPEN_FOLDER) options |= FOS_PICKFOLDERS;
  IFileDialog_SetOptions(dialog, options);
  if (d->title[0] != 0) IFileDialog_SetTitle(dialog, d->title);
  if (d->name[0] != 0) IFileDialog_SetFileName(dialog, d->name);
  if (d->action != OPEN_FOLDER) set_filters(dialog, d);
  IShellItem *item = NULL;
  if (d->folder[0] != 0 && SUCCEEDED(SHCreateItemFromParsingName(d->folder, NULL, &IID_IShellItem, (void **)&item))) {
    IFileDialog_SetFolder(dialog, item);
    IShellItem_Release(item);
  }
  HRESULT result = IFileDialog_Show(dialog, d->owner);
  if (FAILED(result)) return result;
  if (d->action != OPEN_FILES) {
    result = IFileDialog_GetResult(dialog, &item);
    if (FAILED(result)) return result;
    append_item(paths, item);
    IShellItem_Release(item);
    return result;
  }
  IShellItemArray *items = NULL;
  result = IFileOpenDialog_GetResults((IFileOpenDialog *)dialog, &items);
  if (FAILED(result)) return result;
  DWORD count = 0;
  IShellItemArray_GetCount(items, &count);
  for (DWORD i = 0; i < count; i++) {
    if (FAILED(IShellItemArray_GetItemAt(items, i, &item))) continue;
    append_item(paths, item);
    IShellItem_Release(item);
  }
  IShellItemArray_Release(items);
  return result;
}

static DWORD WINAPI run(void *context) {
  tessera_dialog *d = context;
  buffer paths = {0};
  IFileDialog *dialog = NULL;
  bool saves = d->action == SAVE_FILE;
  HRESULT ready = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  HRESULT result = CoCreateInstance(saves ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                    saves ? &IID_IFileSaveDialog : &IID_IFileOpenDialog, (void **)&dialog);
  if (SUCCEEDED(result)) {
    result = show(d, dialog, &paths);
    IFileDialog_Release(dialog);
  }
  if (SUCCEEDED(ready)) CoUninitialize();
  if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
    char reason[80];
    snprintf(reason, sizeof reason, "the file dialog failed with the error 0x%08lx", (unsigned long)result);
    free(paths.text);
    paths = (buffer){0};
    append_text(&paths, reason);
    d->answer.failed = true;
  }
  if (paths.text == NULL) append_text(&paths, "");
  d->answer.text = paths.text;
  return 0;
}

tessera_dialog *tessera_dialog_new(PuglWorld *world, PuglView *view, const tessera_query *query) {
  (void)world;
  tessera_dialog *d = calloc(1, sizeof *d);
  if (d == NULL) abort();
  d->owner = GetAncestor((HWND)puglGetNativeView(view), GA_ROOT);
  d->action = query->action;
  d->title = wide(query->title);
  d->name = wide(query->name);
  d->folder = wide(query->folder);
  for (WCHAR *c = d->folder; *c != 0; c++)
    if (*c == L'/') *c = L'\\';
  d->filters = copy_text(query->filters);
  d->thread = CreateThread(NULL, 0, run, d, 0, &d->thread_id);
  if (d->thread == NULL) d->answer = (tessera_answer){copy_text("the system gives no thread for the file dialog"), true};
  return d;
}

bool tessera_dialog_poll(tessera_dialog *d, tessera_answer *answer) {
  if (d->thread != NULL && WaitForSingleObject(d->thread, 0) != WAIT_OBJECT_0) return false;
  *answer = d->answer;
  d->answer.text = NULL;
  return true;
}

static BOOL CALLBACK close_window(HWND window, LPARAM unused) {
  (void)unused;
  PostMessageW(window, WM_CLOSE, 0, 0);
  return TRUE;
}

void tessera_dialog_free(tessera_dialog *d) {
  if (d->thread != NULL) {
    /* The thread runs this library's code, so it has to end before a host may
       unload the library. The dialog sends messages to its owner meanwhile. */
    while (MsgWaitForMultipleObjects(1, &d->thread, FALSE, 50, QS_SENDMESSAGE) != WAIT_OBJECT_0) {
      MSG message;
      PeekMessageW(&message, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
      EnumThreadWindows(d->thread_id, close_window, 0);
    }
    CloseHandle(d->thread);
  }
  free(d->title);
  free(d->name);
  free(d->folder);
  free(d->filters);
  free(d->answer.text);
  free(d);
}

#elif defined(__APPLE__)

#include <objc/message.h>
#include <objc/runtime.h>

struct tessera_dialog {
  id panel;
  bool done;
  tessera_answer answer;
};

static SEL sel(const char *name) { return sel_registerName(name); }
static id class_of(const char *name) { return (id)objc_getClass(name); }
static id get(id object, const char *name) { return ((id(*)(id, SEL))objc_msgSend)(object, sel(name)); }
static id with(id object, const char *name, id value) { return ((id(*)(id, SEL, id))objc_msgSend)(object, sel(name), value); }
static void set(id object, const char *name, id value) { ((void (*)(id, SEL, id))objc_msgSend)(object, sel(name), value); }
static void set_flag(id object, const char *name, bool value) {
  ((void (*)(id, SEL, BOOL))objc_msgSend)(object, sel(name), value ? YES : NO);
}
static id string(const char *text) {
  return ((id(*)(id, SEL, const char *))objc_msgSend)(class_of("NSString"), sel("stringWithUTF8String:"), text);
}
static unsigned long count_of(id array) { return ((unsigned long (*)(id, SEL))objc_msgSend)(array, sel("count")); }
static id item_of(id array, unsigned long i) {
  return ((id(*)(id, SEL, unsigned long))objc_msgSend)(array, sel("objectAtIndex:"), i);
}

/* The panel takes one list of endings for all types of files. */
static void set_filters(id panel, const char *filters) {
  id endings = get(class_of("NSMutableArray"), "array");
  char *text = copy_text(filters), *rest = text;
  bool every = false;
  for (char *line; (line = next_part(&rest, '\n')) != NULL;) {
    char *list = line;
    next_part(&list, '\t');
    every = every || list == NULL || *list == 0;
    for (char *ending; (ending = next_part(&list, '\t')) != NULL;) set(endings, "addObject:", string(ending[0] == '.' ? ending + 1 : ending));
  }
  free(text);
  if (!every && count_of(endings) > 0) set(panel, "setAllowedFileTypes:", endings);
}

static void answer(tessera_dialog *d, bool picked, bool saves) {
  buffer uris = {0};
  append_text(&uris, "");
  if (picked) {
    id list = saves ? with(class_of("NSArray"), "arrayWithObject:", get(d->panel, "URL")) : get(d->panel, "URLs");
    for (unsigned long i = 0; i < count_of(list); i++) {
      if (i > 0) append_text(&uris, "\n");
      append_text(&uris, ((const char *(*)(id, SEL))objc_msgSend)(get(item_of(list, i), "absoluteString"), sel("UTF8String")));
    }
  }
  d->answer.text = uris.text;
  d->done = true;
}

tessera_dialog *tessera_dialog_new(PuglWorld *world, PuglView *view, const tessera_query *query) {
  (void)world;
  (void)view;
  tessera_dialog *d = calloc(1, sizeof *d);
  if (d == NULL) abort();
  id pool = get(class_of("NSAutoreleasePool"), "new");
  bool saves = query->action == SAVE_FILE;
  d->panel = get(saves ? get(class_of("NSSavePanel"), "savePanel") : get(class_of("NSOpenPanel"), "openPanel"), "retain");
  if (!saves) {
    set_flag(d->panel, "setCanChooseFiles:", query->action != OPEN_FOLDER);
    set_flag(d->panel, "setCanChooseDirectories:", query->action == OPEN_FOLDER);
    set_flag(d->panel, "setAllowsMultipleSelection:", query->action == OPEN_FILES);
  }
  /* A panel for opening shows no title on newer systems, but its message. */
  if (query->title[0] != 0) set(d->panel, saves ? "setTitle:" : "setMessage:", string(query->title));
  if (saves && query->name[0] != 0) set(d->panel, "setNameFieldStringValue:", string(query->name));
  if (query->folder[0] != 0) set(d->panel, "setDirectoryURL:", with(class_of("NSURL"), "fileURLWithPath:", string(query->folder)));
  if (query->action != OPEN_FOLDER) set_filters(d->panel, query->filters);
  /* The panel copies the block. The app's event loop calls it with 1 when the
     user picked a file. */
  void (^handler)(long) = ^(long response) {
    answer(d, response == 1, saves);
  };
  ((void (*)(id, SEL, void (^)(long)))objc_msgSend)(d->panel, sel("beginWithCompletionHandler:"), handler);
  get(pool, "drain");
  return d;
}

bool tessera_dialog_poll(tessera_dialog *d, tessera_answer *answer) {
  if (!d->done) return false;
  *answer = d->answer;
  d->answer.text = NULL;
  return true;
}

void tessera_dialog_free(tessera_dialog *d) {
  /* `cancel:` calls the handler before it returns. */
  if (!d->done) set(d->panel, "cancel:", NULL);
  get(d->panel, "release");
  free(d->answer.text);
  free(d);
}

#else

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <dlfcn.h>

/* The desktop portal shows the dialog of the user's desktop
   (https://flatpak.github.io/xdg-desktop-portal/). A program reaches it over
   D-Bus. libdbus is on every Linux desktop, and loading it at run time spares a
   program without file dialogs the dependency. */

typedef struct {
  const char *name, *message;
  unsigned int bits;
  void *padding;
} dbus_error;

/* Larger than libdbus' `DBusMessageIter`. */
typedef union {
  void *align;
  char bytes[160];
} dbus_iter;

/* The type codes and constants of D-Bus. */
enum { ARRAY = 'a', BYTE = 'y', BOOLEAN = 'b', ENTRY = 'e', OBJECT_PATH = 'o', STRING = 's', STRUCT = 'r', UINT32 = 'u', VARIANT = 'v' };
enum { SESSION_BUS = 0, ERROR_REPLY = 3 };

/* The functions of libdbus: result, name, parameters. A `uint32_t` result or
   parameter is a boolean. */
#define FUNCTIONS(F)                                                               \
  F(void, error_init, (dbus_error *))                                              \
  F(void, error_free, (dbus_error *))                                              \
  F(void *, bus_get_private, (int, dbus_error *))                                  \
  F(void, bus_add_match, (void *, const char *, dbus_error *))                     \
  F(void, connection_set_exit_on_disconnect, (void *, uint32_t))                   \
  F(uint32_t, connection_send, (void *, void *, uint32_t *))                       \
  F(void, connection_flush, (void *))                                              \
  F(uint32_t, connection_read_write, (void *, int))                                \
  F(void *, connection_pop_message, (void *))                                      \
  F(void, connection_close, (void *))                                              \
  F(void, connection_unref, (void *))                                              \
  F(void *, message_new_method_call, (const char *, const char *, const char *, const char *)) \
  F(void, message_unref, (void *))                                                 \
  F(int, message_get_type, (void *))                                               \
  F(uint32_t, message_get_reply_serial, (void *))                                  \
  F(uint32_t, message_is_signal, (void *, const char *, const char *))             \
  F(uint32_t, message_iter_init, (void *, dbus_iter *))                            \
  F(void, message_iter_init_append, (void *, dbus_iter *))                         \
  F(uint32_t, message_iter_append_basic, (dbus_iter *, int, const void *))         \
  F(uint32_t, message_iter_open_container, (dbus_iter *, int, const char *, dbus_iter *)) \
  F(uint32_t, message_iter_close_container, (dbus_iter *, dbus_iter *))            \
  F(int, message_iter_get_arg_type, (dbus_iter *))                                 \
  F(void, message_iter_get_basic, (dbus_iter *, void *))                           \
  F(uint32_t, message_iter_next, (dbus_iter *))                                    \
  F(void, message_iter_recurse, (dbus_iter *, dbus_iter *))

#define DECLARE(result, name, parameters) result(*name) parameters;
static struct {
  FUNCTIONS(DECLARE)
} dbus;

static bool load_dbus(void) {
  static bool loaded;
  if (loaded) return true;
  void *library = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
  if (library == NULL) return false;
  bool complete = true;
#define LOAD(result, name, parameters)                          \
  *(void **)&dbus.name = dlsym(library, "dbus_" #name);         \
  complete = complete && dbus.name != NULL;
  FUNCTIONS(LOAD)
  loaded = complete;
  return complete;
}

struct tessera_dialog {
  /* A connection of its own, so every answer on it belongs to this dialog. The
     portal closes the dialog when the connection ends. */
  void *connection;
  /* The number of the request. */
  uint32_t serial;
  bool done;
  tessera_answer answer;
};

static void finish(tessera_dialog *d, char *text, bool failed) {
  if (d->done) {
    free(text);
    return;
  }
  d->answer = (tessera_answer){text, failed};
  d->done = true;
}

static void fail(tessera_dialog *d, const char *reason) {
  buffer b = {0};
  append_text(&b, "the desktop portal shows no file dialog: ");
  append_text(&b, reason);
  finish(d, b.text, true);
}

/* Appends an entry of a dictionary: its name, and a variant of the type
   `type`, whose value goes into `value`. */
typedef struct {
  dbus_iter entry, value;
} option;

static void begin_option(dbus_iter *options, option *o, const char *name, const char *type) {
  dbus.message_iter_open_container(options, ENTRY, NULL, &o->entry);
  dbus.message_iter_append_basic(&o->entry, STRING, &name);
  dbus.message_iter_open_container(&o->entry, VARIANT, type, &o->value);
}

static void end_option(dbus_iter *options, option *o) {
  dbus.message_iter_close_container(&o->entry, &o->value);
  dbus.message_iter_close_container(options, &o->entry);
}

static void flag_option(dbus_iter *options, const char *name) {
  option o;
  uint32_t yes = 1;
  begin_option(options, &o, name, "b");
  dbus.message_iter_append_basic(&o.value, BOOLEAN, &yes);
  end_option(options, &o);
}

/* A glob that takes `ending` in small and in capital letters. */
static char *glob_of(const char *ending) {
  buffer b = {0};
  append_text(&b, "*");
  for (const char *c = ending; *c != 0; c++) {
    char lower = *c >= 'A' && *c <= 'Z' ? (char)(*c + 32) : *c;
    char pair[4] = {'[', lower, (char)(lower - 32), ']'};
    if (lower >= 'a' && lower <= 'z')
      append(&b, pair, 4);
    else
      append(&b, c, 1);
  }
  return b.text;
}

static void append_glob(dbus_iter *globs, const char *glob) {
  dbus_iter pair;
  uint32_t kind = 0;
  dbus.message_iter_open_container(globs, STRUCT, NULL, &pair);
  dbus.message_iter_append_basic(&pair, UINT32, &kind);
  dbus.message_iter_append_basic(&pair, STRING, &glob);
  dbus.message_iter_close_container(globs, &pair);
}

static void filters_option(dbus_iter *options, const char *filters) {
  if (filters[0] == 0) return;
  option o;
  dbus_iter list;
  begin_option(options, &o, "filters", "a(sa(us))");
  dbus.message_iter_open_container(&o.value, ARRAY, "(sa(us))", &list);
  char *text = copy_text(filters), *rest = text;
  for (char *line; (line = next_part(&rest, '\n')) != NULL;) {
    char *endings = line;
    const char *name = next_part(&endings, '\t');
    if (name == NULL) name = "";
    dbus_iter filter, globs;
    dbus.message_iter_open_container(&list, STRUCT, NULL, &filter);
    dbus.message_iter_append_basic(&filter, STRING, &name);
    dbus.message_iter_open_container(&filter, ARRAY, "(us)", &globs);
    if (endings == NULL || *endings == 0) append_glob(&globs, "*");
    for (char *ending; (ending = next_part(&endings, '\t')) != NULL;) {
      char *glob = glob_of(ending);
      append_glob(&globs, glob);
      free(glob);
    }
    dbus.message_iter_close_container(&filter, &globs);
    dbus.message_iter_close_container(&list, &filter);
  }
  free(text);
  dbus.message_iter_close_container(&o.value, &list);
  end_option(options, &o);
}

/* The path as bytes, with the 0 at its end. */
static void folder_option(dbus_iter *options, const char *folder) {
  if (folder[0] == 0) return;
  option o;
  dbus_iter bytes;
  begin_option(options, &o, "current_folder", "ay");
  dbus.message_iter_open_container(&o.value, ARRAY, "y", &bytes);
  for (size_t i = 0; i <= strlen(folder); i++) dbus.message_iter_append_basic(&bytes, BYTE, &folder[i]);
  dbus.message_iter_close_container(&o.value, &bytes);
  end_option(options, &o);
}

static void name_option(dbus_iter *options, const char *name) {
  if (name[0] == 0) return;
  option o;
  begin_option(options, &o, "current_name", "s");
  dbus.message_iter_append_basic(&o.value, STRING, &name);
  end_option(options, &o);
}

/* The window that the window manager handles, for a view inside it: a window
   manager gives it the property `WM_STATE`. */
static Window top_window(Display *display, Window view) {
  Atom state = XInternAtom(display, "WM_STATE", True);
  Window window = view;
  while (state != None) {
    Atom type = None;
    int format = 0;
    unsigned long count = 0, left = 0;
    unsigned char *data = NULL;
    XGetWindowProperty(display, window, state, 0, 0, False, AnyPropertyType, &type, &format, &count, &left, &data);
    if (data != NULL) XFree(data);
    if (type != None) return window;
    Window root = 0, parent = 0, *children = NULL;
    if (!XQueryTree(display, window, &root, &parent, &children, &(unsigned){0})) return view;
    if (children != NULL) XFree(children);
    if (parent == 0 || parent == root) return view;
    window = parent;
  }
  return view;
}

#define PORTAL "org.freedesktop.portal.Desktop"

static void ask(tessera_dialog *d, const char *window, const tessera_query *query) {
  bool saves = query->action == SAVE_FILE;
  void *call = dbus.message_new_method_call(PORTAL, "/org/freedesktop/portal/desktop", "org.freedesktop.portal.FileChooser",
                                            saves ? "SaveFile" : "OpenFile");
  if (call == NULL) abort();
  dbus_iter all, options;
  const char *title = query->title;
  dbus.message_iter_init_append(call, &all);
  dbus.message_iter_append_basic(&all, STRING, &window);
  dbus.message_iter_append_basic(&all, STRING, &title);
  dbus.message_iter_open_container(&all, ARRAY, "{sv}", &options);
  if (query->action == OPEN_FILES) flag_option(&options, "multiple");
  if (query->action == OPEN_FOLDER) flag_option(&options, "directory");
  if (query->action != OPEN_FOLDER) filters_option(&options, query->filters);
  if (saves) name_option(&options, query->name);
  folder_option(&options, query->folder);
  dbus.message_iter_close_container(&all, &options);
  if (!dbus.connection_send(d->connection, call, &d->serial)) abort();
  dbus.connection_flush(d->connection);
  dbus.message_unref(call);
}

/* D-Bus carries only UTF-8, and libdbus ends the process on other bytes. */
static bool is_utf8(const char *text) {
  const unsigned char *c = (const unsigned char *)text;
  while (*c != 0) {
    int later = *c < 0x80 ? 0 : *c >= 0xC2 && *c < 0xE0 ? 1 : *c >= 0xE0 && *c < 0xF0 ? 2 : *c >= 0xF0 && *c < 0xF5 ? 3 : -1;
    if (later < 0) return false;
    unsigned first = c[0], second = c[1];
    for (int i = 1; i <= later; i++)
      if ((c[i] & 0xC0) != 0x80) return false;
    /* Longer forms than needed, surrogates and numbers past the last character. */
    if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second > 0x9F) || (first == 0xF0 && second < 0x90) ||
        (first == 0xF4 && second > 0x8F))
      return false;
    c += later + 1;
  }
  return true;
}

tessera_dialog *tessera_dialog_new(PuglWorld *world, PuglView *view, const tessera_query *query) {
  tessera_dialog *d = calloc(1, sizeof *d);
  if (d == NULL) abort();
  if (!is_utf8(query->title) || !is_utf8(query->name) || !is_utf8(query->filters)) {
    fail(d, "a text of the question is not UTF-8");
    return d;
  }
  if (!load_dbus()) {
    fail(d, "the library libdbus-1.so.3 is missing");
    return d;
  }
  dbus_error error;
  dbus.error_init(&error);
  d->connection = dbus.bus_get_private(SESSION_BUS, &error);
  if (d->connection == NULL) {
    fail(d, error.message != NULL ? error.message : "there is no session bus");
    dbus.error_free(&error);
    return d;
  }
  dbus.connection_set_exit_on_disconnect(d->connection, 0);
  dbus.bus_add_match(d->connection, "type='signal',interface='org.freedesktop.portal.Request',member='Response'", NULL);
  /* The end of the portal, after which no answer arrives. */
  dbus.bus_add_match(d->connection,
                     "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
                     "member='NameOwnerChanged',arg0='" PORTAL "'",
                     NULL);
  char window[32];
  snprintf(window, sizeof window, "x11:%lx", (unsigned long)top_window(puglGetNativeWorld(world), (Window)puglGetNativeView(view)));
  ask(d, window, query);
  return d;
}

/* The URIs in the dictionary `results` of the portal's answer. */
static char *uris_of(dbus_iter *results) {
  buffer uris = {0};
  dbus_iter entries;
  append_text(&uris, "");
  if (dbus.message_iter_get_arg_type(results) != ARRAY) return uris.text;
  dbus.message_iter_recurse(results, &entries);
  for (; dbus.message_iter_get_arg_type(&entries) == ENTRY; dbus.message_iter_next(&entries)) {
    dbus_iter entry, value, list;
    const char *name = "";
    dbus.message_iter_recurse(&entries, &entry);
    if (dbus.message_iter_get_arg_type(&entry) != STRING) continue;
    dbus.message_iter_get_basic(&entry, &name);
    if (strcmp(name, "uris") != 0 || !dbus.message_iter_next(&entry) || dbus.message_iter_get_arg_type(&entry) != VARIANT) continue;
    dbus.message_iter_recurse(&entry, &value);
    if (dbus.message_iter_get_arg_type(&value) != ARRAY) continue;
    dbus.message_iter_recurse(&value, &list);
    for (; dbus.message_iter_get_arg_type(&list) == STRING; dbus.message_iter_next(&list)) {
      const char *uri = "";
      dbus.message_iter_get_basic(&list, &uri);
      if (uris.size > 0) append_text(&uris, "\n");
      append_text(&uris, uri);
    }
  }
  return uris.text;
}

static void take(tessera_dialog *d, void *message) {
  dbus_iter values;
  bool has_values = dbus.message_iter_init(message, &values);
  if (dbus.message_get_type(message) == ERROR_REPLY && dbus.message_get_reply_serial(message) == d->serial) {
    const char *reason = "the portal refused the request";
    if (has_values && dbus.message_iter_get_arg_type(&values) == STRING) dbus.message_iter_get_basic(&values, &reason);
    fail(d, reason);
    return;
  }
  if (dbus.message_is_signal(message, "org.freedesktop.portal.Request", "Response")) {
    /* 0 for an answer, 1 when the user cancelled, and 2 when the dialog ended
       without either, as when the user closes its window. */
    uint32_t response = 1;
    if (has_values && dbus.message_iter_get_arg_type(&values) == UINT32) dbus.message_iter_get_basic(&values, &response);
    if (response == 0 && dbus.message_iter_next(&values))
      finish(d, uris_of(&values), false);
    else
      finish(d, copy_text(""), false);
    return;
  }
  if (dbus.message_is_signal(message, "org.freedesktop.DBus", "NameOwnerChanged")) {
    const char *owner = "";
    for (int i = 0; has_values && dbus.message_iter_get_arg_type(&values) == STRING; i++, dbus.message_iter_next(&values))
      if (i == 2) dbus.message_iter_get_basic(&values, &owner);
    if (owner[0] == 0) fail(d, "the portal ended");
  }
}

bool tessera_dialog_poll(tessera_dialog *d, tessera_answer *answer) {
  if (!d->done) {
    bool connected = dbus.connection_read_write(d->connection, 0);
    for (void *message; !d->done && (message = dbus.connection_pop_message(d->connection)) != NULL;) {
      take(d, message);
      dbus.message_unref(message);
    }
    if (!connected) fail(d, "the session bus ended");
  }
  if (!d->done) return false;
  *answer = d->answer;
  d->answer.text = NULL;
  return true;
}

void tessera_dialog_free(tessera_dialog *d) {
  if (d->connection != NULL) {
    dbus.connection_close(d->connection);
    dbus.connection_unref(d->connection);
  }
  free(d->answer.text);
  free(d);
}
#endif
