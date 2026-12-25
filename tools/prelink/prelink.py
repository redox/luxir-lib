#!/usr/bin/env python3
"""Turn a link command into one prelinked object with only luxir_* symbols global.

Used as a CMake RULE_LAUNCH_LINK (cmake/LuxirCArchive.cmake): CMake hands over the
full link line of a probe executable (every engine archive, imported dependency and
link option), and instead of linking an executable this script:

  linux: ld -r --force-group-allocation over the inputs plus GCC's libstdc++.a,
         libgcc.a and libgcc_eh.a; GNU unique symbols rewritten to plain globals;
         objcopy --keep-global-symbol per export; ar.
  macos: ld -r over the inputs plus libstdc++.a and libgcc.a (not libgcc_eh.a: its
         unwinder cannot see the final binary's unwind tables, so libSystem's is
         used) with an exported-symbols list; ar.

Recipe and rationale: docs/c-abi.md and the design's spike notes.

  prelink.py --platform {linux,macos} --header H --archive OUT -- <link command>
  prelink.py --ununique FILE
"""
import argparse
import os
import re
import shlex
import struct
import subprocess
import sys
from pathlib import Path

SYSTEM_LIBS = {"c", "m", "pthread", "dl", "rt", "gcc", "gcc_s", "stdc++"}
RUNTIME_LINUX = ["libstdc++.a", "libgcc.a", "libgcc_eh.a"]
RUNTIME_MACOS = ["libstdc++.a", "libgcc.a"]


def exports_from_header(text):
    """Every luxir_* function declared in a C header, sorted and unique."""
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    text = "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))
    return sorted(set(re.findall(r"\b(luxir_[a-z0-9_]+)\s*\(", text)))


def _expand(argv):
    out = []
    for arg in argv:
        if arg.startswith("@") and os.path.isfile(arg[1:]):
            out.extend(_expand(shlex.split(Path(arg[1:]).read_text())))
        else:
            out.append(arg)
    return out


def _inputs(argv, platform, find_lib):
    """Objects and static archives in link order, plus the -u anchors CMake asked for.

    -lNAME resolves through the -L directories, then through `find_lib` (the
    compiler's own libraries: libgomp, libquadmath, libatomic); -fopenmp is -lgomp.
    """
    argv = _expand(argv[1:])  # argv[0] is the compiler driver
    libdirs = [a[2:] for a in argv if a.startswith("-L") and len(a) > 2]
    inputs, anchors, seen = [], [], set()
    it = iter(argv)
    for arg in it:
        if arg == "-fopenmp":
            arg = "-lgomp"
        if arg in ("-o", "-framework", "-arch", "-isysroot", "-Xlinker"):
            next(it, None)
        elif arg.startswith("-Wl,"):
            parts = arg[4:].split(",")
            for i, part in enumerate(parts):
                if part == "-u" and i + 1 < len(parts):
                    anchors.append(parts[i + 1].lstrip("_") if platform == "macos" else parts[i + 1])
        elif arg.startswith("-l"):
            name = arg[2:]
            if name in SYSTEM_LIBS:
                continue
            found = next((str(Path(d) / f"lib{name}.a") for d in libdirs if (Path(d) / f"lib{name}.a").exists()), None)
            if found is None and find_lib is not None:
                found = find_lib(name)
            if found in seen:
                continue
            if found is None:
                print(f"prelink: no static lib{name}.a on the -L path; left to the final link", file=sys.stderr)
            else:
                inputs.append(found)
                seen.add(found)
        elif arg.startswith("-"):
            continue
        elif arg.endswith((".o", ".obj", ".a")):
            inputs.append(arg)
        elif arg.endswith((".so", ".dylib", ".tbd")) or ".so." in arg:
            print(f"prelink: dropping shared library {arg} (the final link must provide it)", file=sys.stderr)
    return inputs, anchors


def plan_prelink(argv, platform, exports, gcc_runtime, archive, find_lib=None, runtime_dir=""):
    """The commands that turn `argv` (a link command) into `archive`.

    With runtime_dir, an input archive named like one there (libgomp.a that CMake's
    OpenMP target names by its full path) is replaced by that PIC rebuild.
    """
    if platform not in ("linux", "macos"):
        raise ValueError(f"unknown platform {platform}")
    inputs, anchors = _inputs(argv, platform, find_lib)
    if runtime_dir:
        inputs = [str(Path(runtime_dir) / Path(i).name) if i.endswith(".a") and (Path(runtime_dir) / Path(i).name).exists()
                  else i for i in inputs]
    obj = str(Path(archive).with_suffix(".o"))
    prefix = "_" if platform == "macos" else ""
    undefined = []
    for sym in anchors + list(exports):
        undefined += ["-u", prefix + sym]
    if platform == "linux":
        runtime = [gcc_runtime[name] for name in RUNTIME_LINUX]
        return [
            ["ld", "-r", "-d", "--force-group-allocation", "-o", obj, *undefined, *inputs, *runtime],
            ["python3", os.path.abspath(__file__), "--ununique", obj],
            ["objcopy", *[f"--keep-global-symbol={e}" for e in exports], obj],
            ["ar", "rcs", archive, obj],
        ]
    runtime = [gcc_runtime[name] for name in RUNTIME_MACOS]
    syms = archive + ".syms"
    return [
        ["ld", "-r", "-arch", "arm64", "-o", obj, *undefined, *inputs, *runtime, "-exported_symbols_list", syms],
        ["ar", "rcs", archive, obj],
    ]


def ununique(path):
    """Rewrite STB_GNU_UNIQUE (10) bindings to STB_GLOBAL (1) in an ELF64 LE file."""
    data = bytearray(Path(path).read_bytes())
    if data[:4] != b"\x7fELF" or len(data) < 64 or data[4] != 2 or data[5] != 1:
        raise ValueError(f"{path}: not an ELF64 little-endian file")
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum = struct.unpack_from("<HH", data, 0x3A)
    if shnum == 0 and shoff:  # 0xff00+ sections: the count is section 0's sh_size
        shnum, = struct.unpack_from("<Q", data, shoff + 0x20)
    count = 0
    for i in range(shnum):
        header = shoff + i * shentsize
        sh_type, = struct.unpack_from("<I", data, header + 4)
        if sh_type != 2:  # SHT_SYMTAB
            continue
        offset, size = struct.unpack_from("<QQ", data, header + 0x18)
        entsize, = struct.unpack_from("<Q", data, header + 0x38)
        for sym in range(offset, offset + size, entsize):
            info = data[sym + 4]
            if info >> 4 == 10:
                data[sym + 4] = (1 << 4) | (info & 0xF)
                count += 1
    Path(path).write_bytes(bytes(data))
    return count


def gcc_runtime_paths(compiler, platform):
    def ask(flag):
        return subprocess.run([compiler, flag], check=True, capture_output=True, text=True).stdout.strip()
    paths = {"libgcc.a": ask("-print-libgcc-file-name")}
    for name in ("libstdc++.a", "libgcc_eh.a"):
        paths[name] = ask(f"-print-file-name={name}")
    needed = RUNTIME_LINUX if platform == "linux" else RUNTIME_MACOS
    for name in needed:
        if not os.path.isabs(paths[name]) or not os.path.exists(paths[name]):
            raise SystemExit(f"prelink: {compiler} has no {name} ({paths[name]})")
    return paths


def with_runtime_dir(paths, runtime_dir):
    """GCC runtime archives, taking those present in runtime_dir (a PIC rebuild) first."""
    if not runtime_dir:
        return paths
    out = dict(paths)
    for name in out:
        candidate = Path(runtime_dir) / name
        if candidate.exists():
            out[name] = str(candidate)
    return out


def runtime_dir_finder(runtime_dir, fallback):
    """-lNAME lookup: runtime_dir/libNAME.a first, then `fallback`."""
    def find(name):
        if runtime_dir and (Path(runtime_dir) / f"lib{name}.a").exists():
            return str(Path(runtime_dir) / f"lib{name}.a")
        return fallback(name)
    return find


def compiler_lib_finder(compiler):
    def find(name):
        out = subprocess.run([compiler, f"-print-file-name=lib{name}.a"], capture_output=True, text=True).stdout.strip()
        return out if os.path.isabs(out) and os.path.exists(out) else None
    return find


def main(argv):
    if len(argv) == 2 and argv[0] == "--ununique":
        print(f"prelink: {argv[1]}: {ununique(argv[1])} unique symbols made global")
        return 0
    if "--" not in argv:
        raise SystemExit("usage: prelink.py --platform P --header H --archive OUT -- <link command>")
    split = argv.index("--")
    parser = argparse.ArgumentParser()
    parser.add_argument("--platform", required=True, choices=["linux", "macos"])
    parser.add_argument("--header", required=True)
    parser.add_argument("--archive", required=True)
    parser.add_argument("--runtime-dir", default="", help="PIC GCC runtime archives to use instead of the compiler's")
    args = parser.parse_args(argv[:split])
    link = argv[split + 1:]
    exports = exports_from_header(Path(args.header).read_text())
    if not exports:
        raise SystemExit(f"prelink: {args.header} declares no luxir_* function")
    os.makedirs(os.path.dirname(os.path.abspath(args.archive)), exist_ok=True)
    if args.platform == "macos":
        Path(args.archive + ".syms").write_text("".join(f"_{e}\n" for e in exports))
    if os.path.exists(args.archive):
        os.remove(args.archive)  # ar appends
    runtime = with_runtime_dir(gcc_runtime_paths(link[0], args.platform), args.runtime_dir)
    plan = plan_prelink(link, args.platform, exports, runtime, args.archive,
                        find_lib=runtime_dir_finder(args.runtime_dir, compiler_lib_finder(link[0])),
                        runtime_dir=args.runtime_dir)
    for cmd in plan:
        subprocess.run(cmd, check=True)
    out = link[link.index("-o") + 1] if "-o" in link else None
    if out:  # the probe executable CMake expects: a stamp
        Path(out).write_text(f"prelinked into {args.archive}\n")
    print(f"prelink: {args.archive}: {len(exports)} exports")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
