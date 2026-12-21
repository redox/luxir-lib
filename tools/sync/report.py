#!/usr/bin/env python3
"""Upstream drift: what changed in luxir between the pin and a newer ref, sorted by what
it means for luxir-lib. Read by the upstream-sync skill before and after a bump.

  tools/lx sync status            # pin vs origin/main: commits behind
  tools/lx sync report [<to-ref>] # markdown report, pin..<to-ref> (default origin/main)
  tools/lx sync report <from> <to>

--no-fetch skips `git fetch` in upstream/ (offline, or the ref is already local).
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/drift"))
import check  # noqa: E402

# Paths whose changes can break the luxir-lib build or tooling even when no source moves.
BUILD_PREFIXES = ("CMakeLists.txt", "CMakePresets.json", "cmake/", "protos/", "deps/",
                  "test/CMakeLists.txt", "tools/benchmarks/deps-key.py", ".devcontainer/")
FEATURE_DOCS = ("docs/features.md",)
INCLUDE = re.compile(r'^\+\s*#\s*include\s*[<"]([^>"]+)[>"]')


def _git(root, *args):
    return subprocess.run(["git", "-C", str(root / "upstream"), *args], check=True,
                          capture_output=True, text=True).stdout


def read_exclusions(root):
    """Excluded upstream paths (files or directories), from both exclusion lists."""
    out = []
    for rel in check.EXCLUDE_FILES:
        out.extend(entry for entry, _ in check.read_exclusions(root / rel))
    return out


def _excluded(path, exclusions):
    for e in exclusions:
        e = e.rstrip("/")
        if path == e or path.startswith(e + "/"):
            return True
    return False


def changed_files(root, old, new):
    """[(status, path, new_path_or_None)] between two upstream refs, renames detected."""
    out = []
    for line in _git(root, "diff", "--name-status", "-M", old, new).splitlines():
        parts = line.split("\t")
        status = parts[0][0]
        if status == "R" and len(parts) == 3:
            out.append(("R", parts[1], parts[2]))
        else:
            out.append((status, parts[-1], None))
    return out


def classify(paths, exclusions):
    """Sort changes into report sections. Each entry reads 'A path', 'M path', 'D path'
    or 'R old -> new'; a rename counts as excluded if either side is."""
    sections = {k: [] for k in ("src_compiled", "src_excluded", "tests_compiled", "tests_excluded",
                                "build", "mirrors", "features", "other")}
    mirrors = set()
    for p in check._our_files(ROOT) if ROOT.exists() else []:
        if p.suffix in check.ASCII_SUFFIXES:
            try:
                mirrors.update(m for m, _ in check.MIRROR.findall(p.read_text(errors="replace")))
            except OSError:
                pass
    for status, path, new_path in paths:
        label = f"R {path} -> {new_path}" if new_path else f"{status} {path}"
        sides = [path] + ([new_path] if new_path else [])
        excluded = any(_excluded(s, exclusions) for s in sides)
        if any(s in mirrors for s in sides):
            sections["mirrors"].append(label)
        elif path.startswith("src/"):
            sections["src_excluded" if excluded else "src_compiled"].append(label)
        elif path.startswith("test/") and not path.startswith(BUILD_PREFIXES):
            sections["tests_excluded" if excluded else "tests_compiled"].append(label)
        elif path.startswith(BUILD_PREFIXES):
            sections["build"].append(label)
        elif path in FEATURE_DOCS:
            sections["features"].append(label)
        else:
            sections["other"].append(label)
    return sections


def excluded_headers(root):
    """Excluded upstream headers: compiling a kept file that includes one couples
    luxir-lib to a transport (or other excluded code)."""
    return [e for e in read_exclusions(root) if e.endswith((".h", ".hpp"))]


def new_coupling(root, old, new, excluded_headers):
    """[(file, header)]: kept src/ and test/ files whose old..new diff adds an #include
    of an excluded header."""
    exclusions = read_exclusions(root)
    headers = set(excluded_headers)
    found = []
    current = None
    for line in _git(root, "diff", "-U0", old, new, "--", "src", "test").splitlines():
        if line.startswith("+++ "):
            path = line[4:]
            current = path[2:] if path.startswith("b/") else None
            if current and _excluded(current, exclusions):
                current = None
            continue
        if not current:
            continue
        m = INCLUDE.match(line)
        if not m:
            continue
        inc = m.group(1)
        candidates = {f"src/{inc}", f"test/{inc}", str(Path(current).parent / inc)}
        for h in sorted(candidates & headers):
            found.append((current, h))
    return found


def render(root, old, new):
    """The markdown drift report for upstream old..new."""
    n = int(_git(root, "rev-list", "--count", f"{old}..{new}").strip() or 0)
    summary = f"{n} commits from {old[:10]} to {new[:10]}" if n else "0 commits behind: nothing to sync"
    lines = [f"# Upstream drift {old[:10]}..{new[:10]}", "", summary, ""]
    if n:
        lines += ["## Commits", ""]
        log = _git(root, "log", "--no-merges", "--format=- %h %s", f"{old}..{new}").splitlines()
        lines += log[:200] + ([f"- ... {len(log) - 200} more"] if len(log) > 200 else []) + [""]
    c = classify(changed_files(root, old, new), read_exclusions(root))
    titles = [
        ("src_compiled", "Engine sources that would be compiled (check build, api, parity)"),
        ("src_excluded", "Excluded engine sources (check shims still match: shims/README.md)"),
        ("tests_compiled", "Upstream tests the parity suite would compile"),
        ("tests_excluded", "Excluded upstream tests (still excluded for the stated reason?)"),
        ("build", "Build, protos and dependencies (vcpkg.json, ports, hook)"),
        ("mirrors", "Files luxir-lib mirrors (regenerate: tools/lx check names them)"),
        ("features", "Feature docs (new capabilities to expose: expose-upstream-feature skill)"),
        ("other", "Other"),
    ]
    for key, title in titles:
        if c[key]:
            lines += [f"## {title}", ""] + [f"- {e}" for e in c[key]] + [""]
    coupling = new_coupling(root, old, new, excluded_headers(root))
    if coupling:
        lines += ["## New includes of excluded headers (coupling ladder decision needed)", ""]
        lines += [f"- {f} includes {h}" for f, h in coupling] + [""]
    if n and not any(c.values()):
        lines += ["No file changes.", ""]
    return "\n".join(lines)


def _resolve(root, ref, fetch):
    if fetch:
        subprocess.run(["git", "-C", str(root / "upstream"), "fetch", "-q", "origin"], check=True)
    return _git(root, "rev-parse", ref).strip()


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", choices=["status", "report"])
    ap.add_argument("refs", nargs="*", help="[<to>] or <from> <to>")
    ap.add_argument("--no-fetch", action="store_true")
    args = ap.parse_args(argv)
    pin = check.read_env(ROOT)["UPSTREAM_COMMIT"]
    if len(args.refs) > 2:
        ap.error("at most two refs")
    old = _resolve(ROOT, args.refs[0], False) if len(args.refs) == 2 else pin
    new_ref = args.refs[-1] if args.refs else "origin/main"
    new = _resolve(ROOT, new_ref, not args.no_fetch)
    if args.command == "status":
        n = int(_git(ROOT, "rev-list", "--count", f"{old}..{new}").strip())
        print(f"upstream: pinned {old[:10]}, {new_ref} {new[:10]}: {n} commits behind")
    else:
        print(render(ROOT, old, new))
    return 0


if __name__ == "__main__":
    sys.exit(main())
