/* What libpugl-macos-ARCH.a adds to pugl. */
#ifndef TESSERA_METAL_H
#define TESSERA_METAL_H

#include <pugl/pugl.h>

/* The backend whose views draw through a Metal layer. */
const PuglBackend *tessera_metal_backend(void);

/* The `CAMetalLayer` of `view`, which must be realized with that backend. */
void *tessera_metal_layer(const PuglView *view);

#endif
