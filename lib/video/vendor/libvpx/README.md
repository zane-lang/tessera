# libvpx

These are the files of [libvpx](https://github.com/webmproject/libvpx) v1.15.2 that `video` compiles: the real-time VP9 encoder in plain C, without assembly. One set of files therefore serves every target. The encoder takes about twice the time of a build with assembly.

`config/` holds the files that libvpx's `configure` and `make` generate:

```sh
configure --target=generic-gnu --disable-vp8 --disable-vp9-decoder --enable-vp9-encoder \
  --disable-examples --disable-tools --disable-docs --disable-unit-tests --disable-webm-io \
  --disable-libyuv --disable-vp9-highbitdepth --enable-pic --disable-postproc \
  --disable-vp9-postproc --enable-multithread --enable-realtime-only
```

tessera changes one line of them: `config/vpx_config.h` sets `HAVE_PTHREAD_H` to 0 on Windows. The other files are libvpx's own, unchanged.

To move to another version, run the two commands on its source. Copy each `.c` file that `make` compiles, the headers that `cc -MM` lists for these files, and the generated files.
