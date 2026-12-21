#!/usr/bin/env bash
# Installs upstream's vcpkg manifest with position-independent code: the dev image's
# container triplet plus -fPIC (vcpkg/triplets/*-pic.cmake), into OUT_DIR/installed.
# The image's own dependencies are not PIC, so the C archive cannot hold them.
#   tools/pic/deps.sh OUT_DIR   (inside the dev image; tools/lx build dist runs it)
set -euo pipefail
out=${1:?usage: deps.sh OUT_DIR}
root=$(cd "$(dirname "$0")/../.." && pwd)
[[ -f $out/.done ]] && exit 0
triplet=${LUXIR_CONTAINER_TRIPLET:?not in the dev image}-pic
cache=$(dirname "$out")
work=$(mktemp -d /tmp/pic-deps.XXXXXX); trap 'rm -rf "$work"' EXIT
mkdir -p "$cache/vcpkg-archives" "$cache/vcpkg-downloads"
export VCPKG_BINARY_SOURCES="clear;files,$cache/vcpkg-archives,readwrite"
rm -rf "$out.tmp"
VCPKG_MAX_CONCURRENCY=${VCPKG_MAX_CONCURRENCY:-$("$root/upstream/tools/build-jobs" 2500)} /opt/vcpkg/vcpkg install \
  --x-manifest-root="$root/upstream/deps" --x-install-root="$out.tmp/installed" \
  --triplet="$triplet" --host-triplet="$triplet" --overlay-triplets="$root/vcpkg/triplets" \
  --x-buildtrees-root="$work/buildtrees" --x-packages-root="$work/packages" \
  --downloads-root="$cache/vcpkg-downloads" --clean-buildtrees-after-build --clean-packages-after-build
"$root/tools/pic/check-pic.sh" "$out.tmp/installed/$triplet/lib/"*.a
rm -rf "$out"; mv "$out.tmp" "$out"; touch "$out/.done"
echo "deps.sh: $out"
