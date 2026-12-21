#!/usr/bin/env python3
"""Cache key of a PIC build (tools/pic): 12 hex digits over what the build depends on.

  key.py deps|runtime ROOT DEV_IMAGE_KEY
"""
import hashlib
import sys
from pathlib import Path

INPUTS = {
    "deps": ["upstream/deps/vcpkg.json", "upstream/deps/vcpkg-configuration.json", "upstream/deps/triplets",
             "upstream/deps/ports", "vcpkg/triplets", "tools/pic/deps.sh", "tools/pic/check-pic.sh"],
    "runtime": ["tools/pic/runtime.sh", "tools/pic/check-pic.sh"],
}


def key(kind, root, image_key):
    h = hashlib.sha256(f"{kind}\0{image_key}\0".encode())
    for rel in INPUTS[kind]:
        path = Path(root) / rel
        files = sorted(p for p in path.rglob("*") if p.is_file()) if path.is_dir() else [path]
        for f in files:
            h.update(str(f.relative_to(root)).encode() + b"\0" + f.read_bytes() + b"\0")
    return h.hexdigest()[:12]


if __name__ == "__main__":
    print(key(sys.argv[1], sys.argv[2], sys.argv[3]))
