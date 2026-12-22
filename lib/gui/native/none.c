/* The desktop runner on a target it does not support yet: macOS, where pugl
   and the GPU library enter a build as archives. */

#include "../desktop.h"

struct tessera_windows { char unused; };
tessera_windows tessera_desktop;

static const char reason[] = "tessera's desktop runner does not support macOS yet";

int32_t tessera_load_image(tessera_windows *windows, int32_t width, int32_t height, zane_bytes rgba) {
  (void)windows, (void)width, (void)height, (void)rgba;
  return 0;
}

int32_t tessera_load_font(tessera_windows *windows, zane_bytes file) {
  (void)windows, (void)file;
  return 0;
}

zane_bytes tessera_run(void *app, zane_bytes title, double width, double height,
                       void (*on_frame)(void *app, zane_span events, double width, double height, double scale, double time)) {
  (void)app, (void)title, (void)width, (void)height, (void)on_frame;
  return (zane_bytes){(const uint8_t *)reason, sizeof reason - 1};
}

void tessera_present(tessera_windows *windows, zane_span quads) { (void)windows, (void)quads; }

zane_bytes tessera_render(tessera_windows *windows, zane_span quads, int32_t width, int32_t height) {
  (void)windows, (void)quads, (void)width, (void)height;
  return (zane_bytes){NULL, 0};
}

zane_bytes tessera_failure(const tessera_windows *windows) {
  (void)windows;
  return (zane_bytes){(const uint8_t *)reason, sizeof reason - 1};
}
