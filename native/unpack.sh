#!/bin/sh
# Downloads wgpu-native's release files, checks each against
# wgpu-native.sha256, and writes the static library for each target to the
# directory $1.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
. "$here/pins.sh"
mkdir -p "$1"
out=$(cd "$1" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

while read -r _ file; do
  curl -fsSL --proto '=https' --retry 3 -o "$file" \
    "https://github.com/gfx-rs/wgpu-native/releases/download/$WGPU_VERSION/$file"
done < "$here/wgpu-native.sha256"
sha256sum --check --strict "$here/wgpu-native.sha256"

while read -r _ file; do
  target=${file#wgpu-}
  target=${target%-release.zip}
  unzip -p "$file" lib/libwgpu_native.a > "$out/libwgpu_native-${target%-gnu}.a"
done < "$here/wgpu-native.sha256"
