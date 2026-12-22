/* Opens a window with the built libpugl-macos-ARCH.a and exits with 0 when
   the window has a Metal layer and pugl reports that the program must draw. */

#include <stdio.h>

#include "metal.h"

static int exposed, width;

static PuglStatus on_event(PuglView *view, const PuglEvent *event) {
  if (event->type == PUGL_CONFIGURE) width = event->configure.width;
  if (event->type == PUGL_UPDATE) puglObscureView(view);
  if (event->type == PUGL_EXPOSE) exposed++;
  return PUGL_SUCCESS;
}

int main(void) {
  PuglWorld *world = puglNewWorld(PUGL_PROGRAM, 0);
  PuglView *view = puglNewView(world);
  puglSetBackend(view, tessera_metal_backend());
  puglSetEventFunc(view, on_event);
  puglSetSizeHint(view, PUGL_DEFAULT_SIZE, 320, 200);
  PuglStatus status = puglRealize(view);
  if (status != PUGL_SUCCESS) return printf("the window cannot open: %s\n", puglStrerror(status)), 1;
  void *layer = tessera_metal_layer(view);
  puglShow(view, PUGL_SHOW_RAISE);
  for (int i = 0; i < 100 && exposed < 3; i++) puglUpdate(world, 0.02);
  printf("layer %s, width %d, drawings %d\n", layer == NULL ? "missing" : "present", width, exposed);
  puglFreeView(view);
  puglFreeWorld(world);
  return layer != NULL && width > 0 && exposed >= 3 ? 0 : 1;
}
