#!/usr/bin/env python3
"""Pack an installed C archive stage into <base>.tar.gz plus <base>.tar.gz.sha256.

The tarball holds the stage under one top directory named after base, with fixed
ownership and timestamps so the same stage packs to the same bytes.
"""
import argparse
import gzip
import hashlib
import io
import sys
import tarfile
from pathlib import Path


def _normalized(info: tarfile.TarInfo) -> tarfile.TarInfo:
    info.uid = info.gid = 0
    info.uname = info.gname = ""
    info.mtime = 0
    info.mode = 0o755 if info.isdir() or info.mode & 0o111 else 0o644
    return info


def pack(stage: Path, base: Path):
    stage = Path(stage)
    base = Path(base)
    if not stage.is_dir():
        sys.exit(f"pack: {stage} is not a directory")
    tarball = base.parent / f"{base.name}.tar.gz"
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode="w", format=tarfile.PAX_FORMAT) as tar:
        for path in sorted(stage.rglob("*")):
            arcname = f"{base.name}/{path.relative_to(stage).as_posix()}"
            tar.add(path, arcname=arcname, recursive=False, filter=_normalized)
    with open(tarball, "wb") as out, gzip.GzipFile(fileobj=out, mode="wb", mtime=0, filename="") as gz:
        gz.write(raw.getvalue())
    digest = hashlib.sha256(tarball.read_bytes()).hexdigest()
    checksum = base.parent / f"{tarball.name}.sha256"
    checksum.write_text(f"{digest}  {tarball.name}\n")
    return tarball, checksum


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage")
    parser.add_argument("base", help="output path without .tar.gz; its name is the top directory")
    args = parser.parse_args()
    tarball, checksum = pack(Path(args.stage), Path(args.base))
    print(f"dist: {tarball}")
    print(f"dist: {checksum}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
