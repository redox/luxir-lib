#!/usr/bin/env python3
"""Check that a prelinked archive defines exactly the header's luxir_* functions.

  check_archive.py --header H [--nm NM] ARCHIVE

Any other defined global symbol (a C++ runtime or dependency symbol, an allocator)
would leak into the consumer's link, so the set must match exactly.
"""
import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from prelink import exports_from_header  # noqa: E402


def defined_globals(nm_output, macho=False):
    """Defined global names from `nm -g` output; Mach-O names lose their leading underscore."""
    names = set()
    for line in nm_output.splitlines():
        fields = line.split()
        if len(fields) != 3:
            continue
        kind, name = fields[1], fields[2]
        if kind == "U" or not (kind.isupper() or kind == "u"):
            continue
        if macho and name.startswith("_"):
            name = name[1:]
        # GCC's lock for a named `omp critical` (faiss): a private-extern common that
        # ld64 -r cannot localize. No dylib exports it; clang's are named *.var.
        if macho and kind == "C" and name.startswith(".gomp_critical_user_"):
            continue
        names.add(name)
    return names


def main(argv):
    parser = argparse.ArgumentParser()
    parser.add_argument("--header", required=True)
    parser.add_argument("--nm", default="nm")
    parser.add_argument("archive")
    args = parser.parse_args(argv)
    out = subprocess.run([args.nm, "-g", args.archive], check=True, capture_output=True, text=True).stdout
    got = defined_globals(out, macho=sys.platform == "darwin")
    want = set(exports_from_header(Path(args.header).read_text()))
    if got == want:
        print(f"check_archive: OK, {len(want)} exports")
        return 0
    for name in sorted(got - want)[:50]:
        print(f"check_archive: unexpected global {name}")
    for name in sorted(want - got):
        print(f"check_archive: missing export {name}")
    print(f"check_archive: FAILED ({len(got - want)} unexpected, {len(want - got)} missing)")
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
