#!/usr/bin/env bash
# Fails unless every archive given links whole into a shared library: the proof that
# it is position-independent code (tools/pic/deps.sh, tools/pic/runtime.sh).
set -euo pipefail
cc=${CC:-gcc}
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
bad=0
# crtbeginS.o/crtendS.o are in every shared library: they define __dso_handle, which
# libstdc++ refers to as a hidden symbol (an error on x86-64 when left undefined).
crt=("$("$cc" -print-file-name=crtbeginS.o)" "$("$cc" -print-file-name=crtendS.o)")
for a in "$@"; do
  if ! "$cc" -shared -nostdlib -o "$tmp/t.so" "${crt[0]}" -Wl,--whole-archive "$a" -Wl,--no-whole-archive "${crt[1]}" \
    2> "$tmp/err"; then
    # Only relocation errors matter; whole-archive links may also hit duplicate members.
    if grep -qE "recompile with -fPIC|can not be used when making a shared object|unresolvable" "$tmp/err"; then
      echo "check-pic: not position-independent: $a"
      grep -m 3 -E "relocation|unresolvable" "$tmp/err" || true
      bad=1
    fi
  fi
done
[[ $bad == 0 ]] && echo "check-pic: $# archives position-independent"
exit $bad
