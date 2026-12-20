#!/usr/bin/env python3
"""Refresh vcpkg/ports/ from upstream/deps/ports/: byte-identical copies, stale ports
removed, luxir-lib's own ports (tools/drift/check.py OWN_PORTS) left alone.

Usage: python3 tools/sync/ports.py   (or: tools/lx sync ports)
"""
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/drift"))
import check  # noqa: E402


def main():
    up, ours = ROOT / check.UPSTREAM_PORTS, ROOT / check.OUR_PORTS
    ours.mkdir(parents=True, exist_ok=True)
    for d in ours.iterdir():
        if d.name in check.OWN_PORTS:
            continue
        if d.is_dir():
            shutil.rmtree(d)
        else:
            d.unlink()
    n = 0
    for f in sorted(p for p in up.rglob("*") if p.is_file()):
        dest = ours / f.relative_to(up)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(f, dest)
        n += 1
    print(f"ports: copied {n} files from {check.UPSTREAM_PORTS} to {check.OUR_PORTS}")
    probs = check.check_ports(ROOT)
    for p in probs:
        print(p, file=sys.stderr)
    return 1 if probs else 0


if __name__ == "__main__":
    sys.exit(main())
