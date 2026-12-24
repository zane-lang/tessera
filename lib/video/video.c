/* VP9 through the vendored libvpx, and a writer for WebM files with one video
   track. Every function writes only the encoder it is given and the memory it
   allocates (spec ffi.md §5.5). */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "video.h"
#include "vpx/vp8cx.h"
#include "vpx/vpx_encoder.h"

enum {
  LARGEST_SIDE = 65535, /* VP9 stores a side in 16 bits */
  SPEED = 5,            /* 0 is the slowest search for a small file, 9 the fastest */
  QUALITY = 20          /* 0 is the best, 63 the worst */
};

/* A growing run of bytes. `failed` stays true once memory ran out. */
typedef struct bytes {
  uint8_t *data;
  size_t size, room;
  bool failed;
} bytes;

/* One compressed frame, at `start` in the encoder's `packets`. */
typedef struct packet {
  size_t start, size;
  int64_t frame;
  bool key;
} packet;

struct tessera_video {
  vpx_codec_ctx_t codec;
  vpx_image_t *image;
  double rate;
  int64_t frames;
  bytes data;    /* the compressed frames, one after another */
  bytes packets; /* an array of `packet` */
  bytes file;
  bool failed, finished;
};

static void put(bytes *b, const void *data, size_t size) {
  if (b->failed || size == 0) return;
  if (size > b->room - b->size) {
    size_t room = b->room < 4096 ? 4096 : b->room;
    while (room - b->size < size && room <= SIZE_MAX / 2) room *= 2;
    uint8_t *grown = room - b->size < size ? NULL : realloc(b->data, room);
    if (grown == NULL) {
      b->failed = true;
      return;
    }
    b->data = grown;
    b->room = room;
  }
  memcpy(b->data + b->size, data, size);
  b->size += size;
}

/* EBML, the format under WebM: an element is an id, a length and its content.
   An id holds its own length. */

static void put_number(bytes *b, uint64_t value, int length) {
  uint8_t out[8];
  for (int i = 0; i < length; i++) out[i] = (uint8_t)(value >> (8 * (length - 1 - i)));
  put(b, out, (size_t)length);
}

static void put_id(bytes *b, uint32_t id) { put_number(b, id, id > 0xffffff ? 4 : id > 0xffff ? 3 : id > 0xff ? 2 : 1); }

/* A length always takes eight bytes, so the size of an element depends on no
   number inside it. */
static void put_head(bytes *b, uint32_t id, uint64_t size) {
  put_id(b, id);
  put_number(b, size | (uint64_t)1 << 56, 8);
}

static void put_unsigned(bytes *b, uint32_t id, uint64_t value) {
  put_head(b, id, 8);
  put_number(b, value, 8);
}

static void put_float(bytes *b, uint32_t id, double value) {
  uint64_t bits;
  memcpy(&bits, &value, sizeof bits);
  put_unsigned(b, id, bits);
}

static void put_text(bytes *b, uint32_t id, const char *text) {
  put_head(b, id, strlen(text));
  put(b, text, strlen(text));
}

/* Writes `content` as the element `id`, and empties `content`. */
static void put_element(bytes *b, uint32_t id, bytes *content) {
  put_head(b, id, content->size);
  put(b, content->data, content->size);
  b->failed = b->failed || content->failed;
  content->size = 0;
}

static int64_t milliseconds(const tessera_video *v, int64_t frame) { return llround((double)frame * 1000.0 / v->rate); }

/* The frames of the cluster that starts at `first`: up to the next key frame,
   and at most 30 seconds, because a block stores its distance from the start of
   its cluster in 16 bits. Returns the number of the frame after them. */
static size_t cluster_end(const tessera_video *v, const packet *packets, size_t count, size_t first) {
  size_t end = first + 1;
  while (end < count && !packets[end].key &&
         milliseconds(v, packets[end].frame) - milliseconds(v, packets[first].frame) <= 30000) {
    end++;
  }
  return end;
}

static void put_info(bytes *b, const tessera_video *v) {
  bytes info = {0};
  put_unsigned(&info, 0x2ad7b1, 1000000); /* times are in milliseconds */
  put_float(&info, 0x4489, (double)v->frames * 1000.0 / v->rate);
  put_text(&info, 0x4d80, "tessera");
  put_text(&info, 0x5741, "tessera");
  put_element(b, 0x1549a966, &info);
  free(info.data);
}

static void put_tracks(bytes *b, const tessera_video *v) {
  bytes colour = {0}, video = {0}, track = {0}, tracks = {0};
  put_unsigned(&colour, 0x55b1, 1); /* the matrix, the transfer and the primaries of BT.709 */
  put_unsigned(&colour, 0x55ba, 1);
  put_unsigned(&colour, 0x55bb, 1);
  put_unsigned(&colour, 0x55b9, 1); /* limited range */
  put_unsigned(&video, 0xb0, v->image->d_w);
  put_unsigned(&video, 0xba, v->image->d_h);
  put_element(&video, 0x55b0, &colour);
  put_unsigned(&track, 0xd7, 1);   /* number */
  put_unsigned(&track, 0x73c5, 1); /* identity */
  put_unsigned(&track, 0x83, 1);   /* video */
  put_unsigned(&track, 0x9c, 0);   /* no lacing */
  put_text(&track, 0x86, "V_VP9");
  put_unsigned(&track, 0x23e383, (uint64_t)llround(1e9 / v->rate));
  put_element(&track, 0xe0, &video);
  put_element(&tracks, 0xae, &track);
  put_element(b, 0x1654ae6b, &tracks);
  free(colour.data);
  free(video.data);
  free(track.data);
  free(tracks.data);
}

/* The table that holds the places of the information, the tracks and the cues,
   counted from the start of the segment. */
static void put_seek_head(bytes *b, uint64_t info, uint64_t tracks, uint64_t cues) {
  const uint32_t ids[] = {0x1549a966, 0x1654ae6b, 0x1c53bb6b};
  const uint64_t places[] = {info, tracks, cues};
  bytes seek = {0}, head = {0};
  for (int i = 0; i < 3; i++) {
    put_head(&seek, 0x53ab, 4);
    put_number(&seek, ids[i], 4);
    put_unsigned(&seek, 0x53ac, places[i]);
    put_element(&head, 0x4dbb, &seek);
  }
  put_element(b, 0x114d9b74, &head);
  free(seek.data);
  free(head.data);
}

static void put_cluster(bytes *b, const tessera_video *v, const packet *packets, size_t first, size_t end) {
  int64_t start = milliseconds(v, packets[first].frame);
  uint64_t size = 1 + 8 + 8;
  for (size_t i = first; i < end; i++) size += 1 + 8 + 4 + packets[i].size;
  put_head(b, 0x1f43b675, size);
  put_unsigned(b, 0xe7, (uint64_t)start);
  for (size_t i = first; i < end; i++) {
    put_head(b, 0xa3, 4 + packets[i].size);
    put_number(b, 0x81, 1); /* track 1 */
    put_number(b, (uint64_t)(milliseconds(v, packets[i].frame) - start), 2);
    put_number(b, packets[i].key ? 0x80 : 0, 1);
    put(b, v->data.data + packets[i].start, packets[i].size);
  }
}

static void put_file(bytes *b, const tessera_video *v) {
  const packet *packets = (const packet *)(const void *)v->packets.data;
  size_t count = v->packets.size / sizeof(packet);
  bytes header = {0}, info = {0}, tracks = {0}, clusters = {0}, cues = {0}, cue = {0}, place = {0}, seek = {0};
  put_info(&info, v);
  put_tracks(&tracks, v);
  put_seek_head(&seek, 0, 0, 0);
  uint64_t info_at = seek.size, tracks_at = info_at + info.size, clusters_at = tracks_at + tracks.size;
  for (size_t first = 0; first < count;) {
    size_t end = cluster_end(v, packets, count, first);
    if (packets[first].key) {
      put_unsigned(&place, 0xf7, 1);
      put_unsigned(&place, 0xf1, clusters_at + clusters.size);
      put_unsigned(&cue, 0xb3, (uint64_t)milliseconds(v, packets[first].frame));
      put_element(&cue, 0xb7, &place);
      put_element(&cues, 0xbb, &cue);
    }
    put_cluster(&clusters, v, packets, first, end);
    first = end;
  }
  seek.size = 0;
  put_seek_head(&seek, info_at, tracks_at, clusters_at + clusters.size);

  put_unsigned(&header, 0x4286, 1);
  put_unsigned(&header, 0x42f7, 1);
  put_unsigned(&header, 0x42f2, 4);
  put_unsigned(&header, 0x42f3, 8);
  put_text(&header, 0x4282, "webm");
  put_unsigned(&header, 0x4287, 4);
  put_unsigned(&header, 0x4285, 2);
  put_element(b, 0x1a45dfa3, &header);
  put_head(b, 0x18538067, clusters_at + clusters.size + 4 + 8 + cues.size);
  put(b, seek.data, seek.size);
  put(b, info.data, info.size);
  put(b, tracks.data, tracks.size);
  put(b, clusters.data, clusters.size);
  b->failed = b->failed || seek.failed || info.failed || tracks.failed || clusters.failed || cue.failed || place.failed;
  put_element(b, 0x1c53bb6b, &cues);
  free(header.data);
  free(info.data);
  free(tracks.data);
  free(clusters.data);
  free(cues.data);
  free(cue.data);
  free(place.data);
  free(seek.data);
}

/* Moves the frames that the codec has finished into `data`. */
static bool collect(tessera_video *v, bool *any) {
  vpx_codec_iter_t iter = NULL;
  const vpx_codec_cx_pkt_t *p;
  while ((p = vpx_codec_get_cx_data(&v->codec, &iter)) != NULL) {
    if (p->kind != VPX_CODEC_CX_FRAME_PKT) continue;
    packet added = {
        .start = v->data.size,
        .size = p->data.frame.sz,
        .frame = p->data.frame.pts,
        .key = (p->data.frame.flags & VPX_FRAME_IS_KEY) != 0,
    };
    put(&v->data, p->data.frame.buf, p->data.frame.sz);
    put(&v->packets, &added, sizeof added);
    *any = true;
  }
  return !v->data.failed && !v->packets.failed;
}

/* The image in the colours of BT.709 with limited range, over black. The two
   colour planes hold one value for each 2 by 2 pixels. */
static void convert(vpx_image_t *image, const uint8_t *rgba) {
  size_t width = image->d_w, height = image->d_h;
  for (size_t top = 0; top < height; top += 2) {
    uint8_t *u = image->planes[VPX_PLANE_U] + (ptrdiff_t)(top / 2) * image->stride[VPX_PLANE_U];
    uint8_t *w = image->planes[VPX_PLANE_V] + (ptrdiff_t)(top / 2) * image->stride[VPX_PLANE_V];
    for (size_t left = 0; left < width; left += 2) {
      int red = 0, green = 0, blue = 0;
      for (size_t i = 0; i < 4; i++) {
        /* The last column and row stand in for the pixels past an odd side. */
        size_t x = left + (i & 1), y = top + (i >> 1);
        size_t from_x = x < width ? x : width - 1, from_y = y < height ? y : height - 1;
        const uint8_t *p = rgba + (from_y * width + from_x) * 4;
        int r = (p[0] * p[3] + 127) / 255, g = (p[1] * p[3] + 127) / 255, b = (p[2] * p[3] + 127) / 255;
        if (x < width && y < height) {
          image->planes[VPX_PLANE_Y][(ptrdiff_t)y * image->stride[VPX_PLANE_Y] + (ptrdiff_t)x] =
              (uint8_t)((11966 * r + 40254 * g + 4064 * b + (16 << 16) + 32768) >> 16);
        }
        red += r;
        green += g;
        blue += b;
      }
      u[left / 2] = (uint8_t)((-6596 * red - 22189 * green + 28784 * blue + (128 << 18) + 131072) >> 18);
      w[left / 2] = (uint8_t)((28784 * red - 26145 * green - 2640 * blue + (128 << 18) + 131072) >> 18);
    }
  }
}

tessera_video *tessera_video_new(int32_t width, int32_t height, double rate) {
  if (width < 1 || height < 1 || width > LARGEST_SIDE || height > LARGEST_SIDE) return NULL;
  if (!(rate >= 0.1 && rate <= 1000.0)) return NULL;
  vpx_codec_iface_t *vp9 = vpx_codec_vp9_cx();
  vpx_codec_enc_cfg_t config;
  if (vpx_codec_enc_config_default(vp9, &config, 0) != VPX_CODEC_OK) return NULL;
  config.g_w = (unsigned)width;
  config.g_h = (unsigned)height;
  config.g_timebase = (vpx_rational_t){1000, (int)lround(rate * 1000.0)};
  /* A constant number, because the number of processors is outside state. */
  config.g_threads = 4;
  config.g_lag_in_frames = 0;
  /* The same quality for every frame, at the bit rate that it takes. */
  config.rc_end_usage = VPX_Q;
  config.rc_min_quantizer = 0;
  config.rc_max_quantizer = 63;
  /* A player seeks to a key frame: one every five seconds at the latest. */
  config.kf_max_dist = (unsigned)ceil(rate * 5.0);

  tessera_video *v = calloc(1, sizeof *v);
  if (v == NULL) return NULL;
  if (vpx_codec_enc_init(&v->codec, vp9, &config, 0) != VPX_CODEC_OK) {
    free(v);
    return NULL;
  }
  v->rate = rate;
  v->image = vpx_img_alloc(NULL, VPX_IMG_FMT_I420, (unsigned)width, (unsigned)height, 16);
  bool ready = v->image != NULL && vpx_codec_control(&v->codec, VP8E_SET_CPUUSED, SPEED) == VPX_CODEC_OK &&
               vpx_codec_control(&v->codec, VP8E_SET_CQ_LEVEL, QUALITY) == VPX_CODEC_OK &&
               vpx_codec_control(&v->codec, VP9E_SET_TILE_COLUMNS, 2) == VPX_CODEC_OK &&
               vpx_codec_control(&v->codec, VP9E_SET_ROW_MT, 1) == VPX_CODEC_OK &&
               vpx_codec_control(&v->codec, VP9E_SET_COLOR_SPACE, VPX_CS_BT_709) == VPX_CODEC_OK &&
               vpx_codec_control(&v->codec, VP9E_SET_COLOR_RANGE, VPX_CR_STUDIO_RANGE) == VPX_CODEC_OK;
  if (!ready) {
    tessera_video_free(v);
    return NULL;
  }
  return v;
}

void tessera_video_free(tessera_video *v) {
  vpx_codec_destroy(&v->codec);
  vpx_img_free(v->image);
  free(v->data.data);
  free(v->packets.data);
  free(v->file.data);
  free(v);
}

bool tessera_video_add(tessera_video *v, zane_bytes rgba) {
  if (v->failed || v->finished) return false;
  if (rgba.size != (size_t)v->image->d_w * v->image->d_h * 4) return false;
  convert(v->image, rgba.data);
  bool any = false;
  v->failed = vpx_codec_encode(&v->codec, v->image, v->frames, 1, 0, VPX_DL_REALTIME) != VPX_CODEC_OK || !collect(v, &any);
  v->frames++;
  return !v->failed;
}

zane_bytes tessera_video_finish(tessera_video *v) {
  zane_bytes empty = {0};
  if (v->failed || v->finished) return empty;
  v->finished = true;
  if (v->frames == 0) return empty;
  bool any = true;
  while (any && !v->failed) {
    any = false;
    v->failed = vpx_codec_encode(&v->codec, NULL, -1, 0, 0, VPX_DL_REALTIME) != VPX_CODEC_OK || !collect(v, &any);
  }
  if (v->failed) return empty;
  put_file(&v->file, v);
  if (v->file.failed) return empty;
  return (zane_bytes){v->file.data, v->file.size};
}
