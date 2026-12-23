/* The GPU renderer: draws a list of `tessera_quad`s into a window's surface
   or into an image. */
#ifndef TESSERA_GPU_H
#define TESSERA_GPU_H

#include <stdbool.h>

#include "../desktop.h"
#include "wgpu.h"

/* The room for the text of an error, in bytes. */
#define TESSERA_ERROR 512

typedef struct tessera_image { uint32_t width, height; uint8_t *rgba; } tessera_image;
typedef struct tessera_font { const uint8_t *data; size_t size; } tessera_font;
typedef struct tessera_gpu tessera_gpu;

struct tessera_windows {
  tessera_image *images;
  size_t image_count;
  /* The fonts the program loaded, from number 2. */
  tessera_font *fonts;
  size_t font_count;
  /* The renderer of the window or the embedded view whose frame is running. */
  tessera_gpu *window;
  /* The view of the desktop runner's window, while it runs. */
  struct tessera_view *view;
  /* The renderer that draws into images, made by its first use. */
  tessera_gpu *offscreen;
  /* Why the last draw into an image failed. */
  char failure[TESSERA_ERROR];
};

/* The renderer for the surface that `surface_source` describes, or for
   images when it is null. When `paced`, presenting a frame waits for the
   display. Null when no GPU can draw, with the reason in
   `error`, which has room for `TESSERA_ERROR` bytes. */
tessera_gpu *tessera_gpu_new(tessera_windows *windows, WGPUChainedStruct *surface_source, bool paced, char *error);
void tessera_gpu_free(tessera_gpu *gpu);

/* The first error the GPU reported, or null. */
const char *tessera_gpu_error(const tessera_gpu *gpu);

/* The size of the window's surface in physical pixels. */
void tessera_gpu_resize(tessera_gpu *gpu, uint32_t width, uint32_t height);

/* Draws `quads` into the window's surface. */
void tessera_gpu_present(tessera_gpu *gpu, zane_span quads);

/* The seconds until the caller has to draw again because the window does not show
   the last frame, or infinity when it does. */
double tessera_gpu_retry(const tessera_gpu *gpu);

#endif
