# Prebuilt libraries

`desktop` draws on the GPU with [wgpu-native](https://github.com/gfx-rs/wgpu-native) and opens windows with [pugl](https://github.com/lv2/pugl). `zanec` compiles C only, so wgpu-native, which is Rust, and pugl's macOS code, which is Objective-C, enter a build as static libraries. The workflow [`native.yml`](../.github/workflows/native.yml) publishes these libraries as files of a tessera release:

- `libwgpu_native-TARGET.a`: the static library from wgpu-native's own release, unchanged.
- `libpugl-macos-ARCH.a`: pugl with the Metal view of `metal.m`.
- `SHA256SUMS`: the SHA-256 of each library.
- The licences of wgpu-native and pugl.

`pins.sh` holds the versions and the release's tag, and `wgpu-native.sha256` the SHA-256 of each file the workflow downloads. The tag is `native-N`. `zane` reads only tags such as `v0.1` as versions of a package, so it ignores this one.

## Publishing a version

1. Change the versions in `pins.sh` and the hashes in `wgpu-native.sha256`, and raise `RELEASE` to a tag that does not exist. The workflow builds and checks the libraries for the pull request, and publishes nothing. It skips pugl when pugl passed before with the same files.
2. Merge the pull request.
3. On GitHub, open Actions, then "Native libraries", then "Run workflow" on the branch `main`. The workflow stops when the tag exists, so the files of a published release never change.
4. Copy each file's URL and its hash from `SHA256SUMS` into the `archive` rows of `lib/desktop/package.coda`.
