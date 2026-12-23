/* A desktop portal for the checks of the file dialog. It runs on a D-Bus daemon
   of its own, so the checks need no desktop and show no dialog. */

#include "host.h"

#if defined(__linux__)

#include <dlfcn.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef union {
  void *align;
  char bytes[160];
} iter;

static struct {
  void *(*bus_get_private)(int, void *);
  int (*bus_request_name)(void *, const char *, unsigned, void *);
  void (*connection_set_exit_on_disconnect)(void *, uint32_t);
  uint32_t (*connection_read_write)(void *, int);
  void *(*connection_pop_message)(void *);
  uint32_t (*connection_send)(void *, void *, uint32_t *);
  void (*connection_flush)(void *);
  void (*connection_close)(void *);
  void (*connection_unref)(void *);
  int (*message_get_type)(void *);
  const char *(*message_get_member)(void *);
  const char *(*message_get_interface)(void *);
  const char *(*message_get_sender)(void *);
  void *(*message_new_method_return)(void *);
  void *(*message_new_signal)(const char *, const char *, const char *);
  uint32_t (*message_set_destination)(void *, const char *);
  void (*message_unref)(void *);
  uint32_t (*message_iter_init)(void *, iter *);
  void (*message_iter_init_append)(void *, iter *);
  uint32_t (*message_iter_append_basic)(iter *, int, const void *);
  uint32_t (*message_iter_open_container)(iter *, int, const char *, iter *);
  uint32_t (*message_iter_close_container)(iter *, iter *);
  int (*message_iter_get_arg_type)(iter *);
  void (*message_iter_get_basic)(iter *, void *);
  uint32_t (*message_iter_next)(iter *);
  void (*message_iter_recurse)(iter *, iter *);
} dbus;

static void *connection;
static pid_t daemon_pid;
static char sender[64];
/* The text of the last request, and its size. */
static char asked[2048];
static size_t length;

static bool load(void) {
  void *library = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
  if (library == NULL) return false;
#define LOAD(name) \
  if ((*(void **)&dbus.name = dlsym(library, "dbus_" #name)) == NULL) return false;
  LOAD(bus_get_private) LOAD(bus_request_name) LOAD(connection_set_exit_on_disconnect) LOAD(connection_read_write)
  LOAD(connection_pop_message) LOAD(connection_send) LOAD(connection_flush) LOAD(connection_close) LOAD(connection_unref)
  LOAD(message_get_type) LOAD(message_get_member) LOAD(message_get_interface) LOAD(message_get_sender) LOAD(message_new_method_return)
  LOAD(message_new_signal) LOAD(message_set_destination) LOAD(message_unref) LOAD(message_iter_init) LOAD(message_iter_init_append)
  LOAD(message_iter_append_basic) LOAD(message_iter_open_container) LOAD(message_iter_close_container) LOAD(message_iter_get_arg_type)
  LOAD(message_iter_get_basic) LOAD(message_iter_next) LOAD(message_iter_recurse)
  return true;
}

bool test_portal_start(test_host *host) {
  (void)host;
  char address[256] = "", pid[32] = "";
  FILE *out = popen("dbus-daemon --session --fork --nopidfile --print-address=1 --print-pid=1", "r");
  if (out == NULL) return false;
  bool started = fgets(address, sizeof address, out) != NULL && fgets(pid, sizeof pid, out) != NULL;
  pclose(out);
  if (!started || !load()) return false;
  address[strcspn(address, "\n")] = 0;
  daemon_pid = (pid_t)atoi(pid);
  setenv("DBUS_SESSION_BUS_ADDRESS", address, 1);
  connection = dbus.bus_get_private(0, NULL);
  if (connection == NULL) return false;
  dbus.connection_set_exit_on_disconnect(connection, 0);
  /* 1 for the first owner of the name. */
  return dbus.bus_request_name(connection, "org.freedesktop.portal.Desktop", 0, NULL) == 1;
}

static void add(const char *text) {
  int size = snprintf(asked + length, sizeof asked - length, "%s", text);
  length += (size_t)size;
  if (length >= sizeof asked) length = sizeof asked - 1;
}

/* Writes the values from `at` on. A list of bytes becomes a text. */
static void write_values(iter *at) {
  for (int type; (type = dbus.message_iter_get_arg_type(at)) != 0; dbus.message_iter_next(at)) {
    if (type == 's') {
      const char *text;
      dbus.message_iter_get_basic(at, &text);
      add(strncmp(text, "x11:", 4) == 0 ? "x11" : text);
    } else if (type == 'u' || type == 'b') {
      uint32_t number;
      char text[16];
      dbus.message_iter_get_basic(at, &number);
      snprintf(text, sizeof text, "%u", number);
      add(text);
    } else if (type == 'y') {
      char byte[2] = "";
      dbus.message_iter_get_basic(at, byte);
      add(byte[0] == 0 ? "$" : byte);
      continue;
    } else {
      iter inner;
      dbus.message_iter_recurse(at, &inner);
      add("(");
      write_values(&inner);
      add(")");
    }
    add(" ");
  }
}

zane_bytes test_portal_asked(test_host *host) {
  (void)host;
  length = 0;
  asked[0] = 0;
  dbus.connection_read_write(connection, 0);
  for (void *message; (message = dbus.connection_pop_message(connection)) != NULL; dbus.message_unref(message)) {
    const char *interface = dbus.message_get_interface(message);
    if (dbus.message_get_type(message) != 1 || interface == NULL || strcmp(interface, "org.freedesktop.portal.FileChooser") != 0) continue;
    iter values;
    snprintf(sender, sizeof sender, "%s", dbus.message_get_sender(message));
    add(dbus.message_get_member(message));
    add(" ");
    if (dbus.message_iter_init(message, &values)) write_values(&values);
    void *reply = dbus.message_new_method_return(message);
    const char *path = "/org/freedesktop/portal/desktop/request/1";
    dbus.message_iter_init_append(reply, &values);
    dbus.message_iter_append_basic(&values, 'o', &path);
    dbus.connection_send(connection, reply, NULL);
    dbus.message_unref(reply);
  }
  dbus.connection_flush(connection);
  zane_bytes out = {NULL, length};
  if (length == 0) return out;
  out.data = zane_bytes_alloc(length);
  memcpy((void *)out.data, asked, length);
  return out;
}

void test_portal_answer(test_host *host, int32_t response, zane_bytes uri) {
  (void)host;
  void *message = dbus.message_new_signal("/org/freedesktop/portal/desktop/request/1", "org.freedesktop.portal.Request", "Response");
  iter all, results, entry, value, list;
  uint32_t number = (uint32_t)response;
  const char *name = "uris";
  char *text = calloc(uri.size + 1, 1);
  if (uri.size > 0) memcpy(text, uri.data, uri.size);
  dbus.message_set_destination(message, sender);
  dbus.message_iter_init_append(message, &all);
  dbus.message_iter_append_basic(&all, 'u', &number);
  dbus.message_iter_open_container(&all, 'a', "{sv}", &results);
  dbus.message_iter_open_container(&results, 'e', NULL, &entry);
  dbus.message_iter_append_basic(&entry, 's', &name);
  dbus.message_iter_open_container(&entry, 'v', "as", &value);
  dbus.message_iter_open_container(&value, 'a', "s", &list);
  for (char *line = strtok(text, "\n"); line != NULL; line = strtok(NULL, "\n")) dbus.message_iter_append_basic(&list, 's', &line);
  dbus.message_iter_close_container(&value, &list);
  dbus.message_iter_close_container(&entry, &value);
  dbus.message_iter_close_container(&results, &entry);
  dbus.message_iter_close_container(&all, &results);
  dbus.connection_send(connection, message, NULL);
  dbus.connection_flush(connection);
  dbus.message_unref(message);
  free(text);
}

void test_portal_leave(test_host *host) {
  (void)host;
  if (connection != NULL) {
    dbus.connection_close(connection);
    dbus.connection_unref(connection);
    connection = NULL;
  }
}

void test_portal_stop(test_host *host) {
  test_portal_leave(host);
  if (daemon_pid > 0) kill(daemon_pid, SIGTERM);
  daemon_pid = 0;
}

#endif
