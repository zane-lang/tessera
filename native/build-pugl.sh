#!/bin/sh
# Builds pugl for macOS from the checkout $1, with the Metal view of metal.m,
# and writes libpugl-macos-ARCH.a for both processors to the directory $2.
# Runs on macOS. pugl's macOS code is Objective-C, which `zanec` does not
# compile.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
. "$here/pins.sh"
pugl=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
test "$(git -C "$pugl" rev-parse HEAD)" = "$PUGL_COMMIT"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

for pair in aarch64:arm64 x86_64:x86_64; do
  dir=$work/${pair%:*}
  mkdir "$dir"
  for source in "$pugl/src/common.c" "$pugl/src/internal.c" "$pugl/src/mac.m" "$here/metal.m"; do
    # `zanec` compiles a package's C for macOS 11.0 as well.
    clang -arch "${pair#*:}" -mmacosx-version-min=11.0 -O2 -DPUGL_STATIC \
      -I "$pugl/include" -I "$pugl/src" -ffile-prefix-map="$pugl=pugl" -ffile-prefix-map="$here=native" \
      -c "$source" -o "$dir/$(basename "$source").o"
  done
  # -D leaves out times and owners, so that equal objects make equal files.
  libtool -static -D -o "$out/libpugl-macos-${pair%:*}.a" "$dir"/*.o
done
