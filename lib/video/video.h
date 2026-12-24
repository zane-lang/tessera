#include <stdbool.h>
#include <zane_ffi.h>

/* Encodes frames as VP9 and packs them into a WebM file. An encoder keeps the
   compressed video in memory until `tessera_video_finish`, because a WebM file
   names its own length and the places of its key frames near its start. */
typedef struct tessera_video tessera_video;

/* A new encoder for frames of `width` by `height` pixels, `rate` of them each
   second, or a null pointer when it cannot encode such a video. */
tessera_video *tessera_video_new(int32_t width, int32_t height, double rate);
void tessera_video_free(tessera_video *v);

/* Adds a frame: rows of pixels from the top, four bytes each (RGBA), with
   straight alpha. The video shows the frame over black. False when the frame
   has another size or the encoder failed. */
bool tessera_video_add(tessera_video *v, zane_bytes rgba);

/* Ends the video and returns the WebM file, or an empty view when the video
   holds no frame or the encoder failed. The encoder takes no frame after it. */
zane_bytes tessera_video_finish(tessera_video *v);
