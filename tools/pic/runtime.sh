#!/usr/bin/env bash
# Rebuilds the dev image GCC's static runtime archives as position-independent code.
# The image's libstdc++.a and libgomp.a are not PIC, so a C archive holding them
# cannot be linked into a PIE executable or a shared library. Same GCC release, from
# upstream's pinned source, configured with the image compiler's own options and the
# target libraries compiled with -fPIC (not --with-pic: that defines PIC, which turns
# libgomp's and libstdc++'s static symbols into versioned shared-library aliases);
# only the target libraries are kept, and each must define the stock one's symbols.
# GMP, MPFR and MPC are built in-tree from GCC's own checksummed list
# (contrib/download_prerequisites): the x86-64 image's compiler is a prebuilt
# release with no development headers for them. Of the image compiler's languages only
# C, C++ and Fortran are kept (libgomp.a carries Fortran OpenACC wrappers when Fortran
# is configured; the other front ends are not needed), and no multilib (that compiler
# also builds 32-bit libraries, and the image has no 32-bit libc headers).
#   tools/pic/runtime.sh OUT_DIR   (inside the dev image; tools/lx build dist runs it)
set -euo pipefail
out=${1:?usage: runtime.sh OUT_DIR}
root=$(cd "$(dirname "$0")/../.." && pwd)
[[ -f $out/.done ]] && exit 0
dockerfile=$root/upstream/.devcontainer/Dockerfile
ver=$(gcc -dumpfullversion)
pin=$(sed -n 's/^ARG GCC_VERSION=//p' "$dockerfile" | head -1)
sha=$(sed -n 's/^ARG GCC_SOURCE_SHA512=//p' "$dockerfile" | head -1)
[[ $ver == "$pin" && -n $sha ]] || { echo "runtime.sh: image GCC $ver, upstream pins $pin (sha512 '${sha:0:12}')"; exit 1; }
cfg=$(gcc -v 2>&1 | sed -n 's/^Configured with: //p')
work=$(mktemp -d /tmp/pic-runtime.XXXXXX); trap 'rm -rf "$work"' EXIT
mkdir -p "$work/src" "$work/build"
curl -fsSL --retry 3 "https://gcc.gnu.org/pub/gcc/releases/gcc-$ver/gcc-$ver.tar.xz" -o "$work/gcc.tar.xz"
echo "$sha  $work/gcc.tar.xz" | sha512sum -c - >/dev/null
tar -xJf "$work/gcc.tar.xz" -C "$work/src" --strip-components=1
(cd "$work/src" && ./contrib/download_prerequisites --no-isl > "$work/prerequisites.log" 2>&1) \
  || { tail -20 "$work/prerequisites.log"; echo "runtime.sh: GCC prerequisites failed"; exit 1; }
eval "set -- $cfg"; shift  # drop the configure script path
args=() languages=c,c++
for a in "$@"; do
  [[ $a == --enable-languages=*fortran* ]] && languages=c,c++,fortran
  case $a in
    --prefix=*|--libdir=*|--enable-libsanitizer|--enable-bootstrap|--enable-languages=*) ;;
    --with-gmp*|--with-mpfr*|--with-mpc*|--with-isl*|--enable-multilib|--disable-multilib|--with-multilib-list=*) ;;
    *) args+=("$a") ;;
  esac
done
args+=(--prefix="$work/prefix" --disable-libsanitizer --disable-bootstrap --enable-languages="$languages" --disable-multilib
  "CFLAGS_FOR_TARGET=-g -O2 -fPIC" "CXXFLAGS_FOR_TARGET=-g -O2 -fPIC")
jobs=$("$root/upstream/tools/build-jobs" 2500)
cd "$work/build"
echo "runtime.sh: GCC $ver, ${#args[@]} configure options, $jobs jobs"
"$work/src/configure" "${args[@]}" > configure.log 2>&1 || { tail -30 configure.log; exit 1; }
make -j"$jobs" all-gcc > make.log 2>&1 || { tail -40 make.log; exit 1; }
# GCC has no FCFLAGS_FOR_TARGET: target libraries take FCFLAGS from the environment
# when make configures them (libgomp's openacc.f90).
FCFLAGS="-g -O2 -fPIC" make -j"$jobs" all-target-libgcc all-target-libstdc++-v3 all-target-libgomp >> make.log 2>&1 \
  || { tail -40 make.log; exit 1; }
mkdir -p "$out.tmp"
for p in '*/libstdc++-v3/src/.libs/libstdc++.a' '*/libgomp/.libs/libgomp.a' '*/libgcc/libgcc.a' '*/libgcc/libgcc_eh.a'; do
  f=$(find "$work/build" -path "$p" | head -1)
  [[ -n $f ]] || { echo "runtime.sh: no $p in the build"; exit 1; }
  cp "$f" "$out.tmp/"
done
"$root/tools/pic/check-pic.sh" "$out.tmp"/*.a
# Same global symbols as the archives the image compiler ships.
globals() { nm -g --defined-only "$1" 2>/dev/null | awk 'NF == 3 { print $3 }' | sort -u; }
for a in "$out.tmp"/*.a; do
  stock=$(gcc -print-file-name="$(basename "$a")")
  if ! diff <(globals "$stock") <(globals "$a") > "$work/symbols.diff"; then
    echo "runtime.sh: $(basename "$a") defines other symbols than $stock:"; head -20 "$work/symbols.diff"; exit 1
  fi
done
rm -rf "$out"; mv "$out.tmp" "$out"; touch "$out/.done"
echo "runtime.sh: $out"
