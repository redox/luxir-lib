#!/usr/bin/env python3
"""Repository invariants for luxir-lib. No compiler needed; runs in seconds.

Usage: tools/drift/check.py [--root DIR]   (exit 1 when any check fails)

Checks:
  - upstream/ is at the pinned commit (sync/upstream.env UPSTREAM_COMMIT) and unmodified
  - every line of sync/exclude-*.txt names an existing upstream path and has a reason
  - patches/ holds no more patches than PATCH_BUDGET
  - tests/api (outside tests/api/internal) includes no upstream header
  - our own files are ASCII only (upstream rule: no em dashes or other non-ASCII)
  - every upstream vcpkg dependency is either in our vcpkg.json or in sync/deps-dropped.txt
Extra checks register in CHECKS.
"""

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

EXCLUDE_FILES = ("sync/exclude-src.txt", "sync/exclude-tests.txt")
# Our files that must be ASCII. upstream/, build trees and agent scratch are skipped.
ASCII_DIRS = ("include", "src", "shims", "tests", "examples", "tools", "cmake", "sync",
              "docs", ".agent", ".github", "vcpkg")
ASCII_SUFFIXES = {".cpp", ".h", ".hpp", ".cc", ".py", ".md", ".cmake", ".txt", ".json",
                  ".yml", ".yaml", ".sh", ".in", ".env", ".ndjson", ""}
SKIP_PARTS = {"upstream", "build", ".git", ".superpowers", "__pycache__"}
UPSTREAM_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"](luxir/[^>"]+)[>"]', re.M)


def read_env(root):
    env = {}
    p = root / "sync/upstream.env"
    if p.exists():
        for line in p.read_text().splitlines():
            line = line.strip()
            if line and not line.startswith("#") and "=" in line:
                k, v = line.split("=", 1)
                env[k.strip()] = v.strip()
    return env


def read_exclusions(path):
    """Lines 'path  # reason'. Blank lines and lines starting with '#' are ignored.
    Returns [(path, reason)]; reason is '' when missing."""
    out = []
    if not Path(path).exists():
        return out
    for raw in Path(path).read_text().splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        entry, _, reason = line.partition("#")
        out.append((entry.strip(), reason.strip()))
    return out


def _git(cwd, *args):
    r = subprocess.run(["git", "-C", str(cwd), *args], capture_output=True, text=True)
    return r.returncode, r.stdout.strip()


def check_pin(root):
    up = root / "upstream"
    if not (up / ".git").exists():
        return ["upstream/ is not checked out (git submodule update --init)"]
    probs = []
    want = read_env(root).get("UPSTREAM_COMMIT", "")
    rc, head = _git(up, "rev-parse", "HEAD")
    if rc != 0 or head != want:
        probs.append(f"upstream pin mismatch: upstream/ is at {head or '?'}, sync/upstream.env says {want or '?'}")
    rc, status = _git(up, "status", "--porcelain")
    if status:
        probs.append("upstream/ has local modifications (never edit upstream/):\n  " + status.replace("\n", "\n  "))
    return probs


def check_exclusions(root):
    probs = []
    for rel in EXCLUDE_FILES:
        for entry, reason in read_exclusions(root / rel):
            if not reason:
                probs.append(f"{rel}: '{entry}' has no reason (format: 'path  # reason')")
            if not (root / "upstream" / entry.rstrip("/")).exists():
                probs.append(f"{rel}: '{entry}' does not exist upstream (stale exclusion?)")
    return probs


def patch_count(root):
    d = root / "patches"
    return len([p for p in d.glob("*.patch")]) if d.exists() else 0


def check_patches(root):
    budget = int(read_env(root).get("PATCH_BUDGET", "0"))
    n = patch_count(root)
    if n > budget:
        return [f"patch budget exceeded: {n} patches in patches/, budget {budget} (see docs/upstream-sync.md)"]
    return []


def check_api_includes(root):
    probs = []
    api = root / "tests/api"
    if not api.exists():
        return probs
    for p in sorted(api.rglob("*")):
        if not p.is_file() or "internal" in p.relative_to(api).parts:
            continue
        for m in UPSTREAM_INCLUDE.finditer(p.read_text(errors="replace")):
            probs.append(f"{p.relative_to(root)}: includes upstream header {m.group(1)}; "
                         "api tests use <luxir_lib/...> only (or move to tests/api/internal/)")
    return probs


def _our_files(root):
    for d in ASCII_DIRS:
        base = root / d
        if not base.exists():
            continue
        for p in base.rglob("*"):
            if p.is_file() and not (SKIP_PARTS & set(p.relative_to(root).parts)):
                yield p
    for p in root.glob("*"):
        if p.is_file():
            yield p


def check_ascii(root):
    probs = []
    for p in sorted(set(_our_files(root))):
        if p.suffix not in ASCII_SUFFIXES and p.name not in ("lx",):
            continue
        data = p.read_bytes()
        try:
            data.decode("ascii")
        except UnicodeDecodeError:
            text = data.decode("utf-8", errors="replace")
            for n, line in enumerate(text.splitlines(), 1):
                if any(ord(c) > 127 for c in line):
                    probs.append(f"{p.relative_to(root)}:{n}: non-ASCII character (use ASCII; '-' not em dash)")
                    break
    return probs


def _dep_names(manifest):
    names = set()

    def add(items):
        for d in items or []:
            names.add(d if isinstance(d, str) else d["name"])

    add(manifest.get("dependencies"))
    for feat in (manifest.get("features") or {}).values():
        add(feat.get("dependencies"))
    return names


def check_deps(root):
    up_manifest = root / "upstream/deps/vcpkg.json"
    ours_manifest = root / "vcpkg.json"
    if not up_manifest.exists() or not ours_manifest.exists():
        return []
    upstream = _dep_names(json.loads(up_manifest.read_text()))
    ours = _dep_names(json.loads(ours_manifest.read_text()))
    dropped = {e for e, _ in read_exclusions(root / "sync/deps-dropped.txt")}
    probs = []
    for d in sorted(upstream - ours - dropped):
        probs.append(f"upstream vcpkg dependency '{d}' is neither in vcpkg.json nor in sync/deps-dropped.txt")
    for d in sorted(ours & dropped):
        probs.append(f"dependency '{d}' is both in vcpkg.json and sync/deps-dropped.txt")
    for d in sorted(dropped - upstream):
        probs.append(f"sync/deps-dropped.txt: '{d}' is not an upstream dependency (stale?)")
    for e, reason in read_exclusions(root / "sync/deps-dropped.txt"):
        if not reason:
            probs.append(f"sync/deps-dropped.txt: '{e}' has no reason")
    return probs


MIRROR = re.compile(r"^\s*(?://|#)\s*mirrors:\s*(\S+)\s*@\s*([0-9a-f]{40})\s*$", re.M)


def check_mirrors(root):
    """Files that copy an upstream file declare `mirrors: <upstream path> @ <git blob>`;
    the blob must still be upstream's, so an upstream change forces a re-sync."""
    probs = []
    up = root / "upstream"
    for p in sorted(set(_our_files(root))):
        if p.suffix not in ASCII_SUFFIXES:
            continue
        try:
            text = p.read_text(errors="replace")
        except OSError:
            continue
        for path, blob in MIRROR.findall(text):
            rel = p.relative_to(root)
            if not (up / path).exists():
                probs.append(f"{rel}: mirrors '{path}', which does not exist upstream")
                continue
            r = subprocess.run(["git", "-C", str(up), "rev-parse", f"HEAD:{path}"],
                               capture_output=True, text=True)
            current = r.stdout.strip()
            if current != blob:
                probs.append(f"{rel}: stale mirror of '{path}' (recorded {blob[:12]}, upstream {current[:12]}); "
                             f"re-apply it (see the file's header)")
    return probs


FLAKY_FILE = "sync/flaky-tests.txt"


def check_flaky(root):
    """Each sync/flaky-tests.txt entry (Suite.name  # reason) names a test upstream defines."""
    probs = []
    path = root / FLAKY_FILE
    if not path.exists():
        return probs
    tests_dir = root / "upstream/test"
    sources = [p.read_text(errors="replace") for p in tests_dir.rglob("*.cpp")] if tests_dir.exists() else []
    for entry, reason in read_exclusions(path):
        if not reason:
            probs.append(f"{FLAKY_FILE}: '{entry}' has no reason (format: 'Suite.name  # reason')")
        suite, _, name = entry.partition(".")
        pat = re.compile(r"\bTEST(?:_F|_P)?\s*\(\s*" + re.escape(suite) + r"\s*,\s*" + re.escape(name) + r"\s*\)")
        if not name or not any(pat.search(t) for t in sources):
            probs.append(f"{FLAKY_FILE}: '{entry}': no such upstream test (renamed or removed?)")
    return probs


UPSTREAM_PORTS = "upstream/deps/ports"
OUR_PORTS = "vcpkg/ports"
OWN_PORTS = {"luxir-lib"}  # ports luxir-lib authors; every other port is an upstream copy


def check_ports(root):
    """vcpkg/ports/ holds byte-identical copies of upstream's overlay ports (tools/lx sync
    ports refreshes them) next to luxir-lib's own port, so a vcpkg consumer needs one
    overlay directory."""
    probs = []
    up, ours = root / UPSTREAM_PORTS, root / OUR_PORTS
    if up.exists():
        for f in sorted(p for p in up.rglob("*") if p.is_file()):
            rel = f.relative_to(up)
            copy = ours / rel
            if not copy.exists():
                probs.append(f"{OUR_PORTS}/{rel}: missing copy of {UPSTREAM_PORTS}/{rel} (run tools/lx sync ports)")
            elif copy.read_bytes() != f.read_bytes():
                probs.append(f"{OUR_PORTS}/{rel}: differs from upstream (run tools/lx sync ports; never edit copies)")
    if ours.exists():
        for d in sorted(p for p in ours.iterdir() if p.is_dir()):
            if d.name not in OWN_PORTS and not (up / d.name).is_dir():
                probs.append(f"{OUR_PORTS}/{d.name}: no longer an upstream port (run tools/lx sync ports)")
    return probs


OWN_PORT_MANIFEST = "vcpkg/ports/luxir-lib/vcpkg.json"
PORT_HOST_TOOLS = {"vcpkg-cmake", "vcpkg-cmake-config"}


def _dep_name(d):
    return d if isinstance(d, str) else d.get("name")


def check_own_port(root):
    """luxir-lib's port carries the upstream version and the root manifest's dependencies."""
    path = root / OWN_PORT_MANIFEST
    if not path.exists():
        return []
    probs = []
    port = json.loads(path.read_text())
    want = read_env(root).get("UPSTREAM_VERSION")
    if want and port.get("version") != want:
        probs.append(f"{OWN_PORT_MANIFEST}: port version {port.get('version')} != UPSTREAM_VERSION {want}")
    manifest = json.loads((root / "vcpkg.json").read_text())
    port_deps = [d for d in port.get("dependencies", []) if _dep_name(d) not in PORT_HOST_TOOLS]
    if port_deps != manifest.get("dependencies", []):
        probs.append(f"{OWN_PORT_MANIFEST}: port dependencies differ from vcpkg.json (keep them identical)")
    return probs


LX_CALL = re.compile(r"tools/lx ([a-z][a-z-]*)(?: ([a-z][a-z0-9-]*))?")
MD_LINK = re.compile(r"\[[^\]]*\]\(([^)\s]+)\)")


def _case_labels(text, func=None):
    """Labels of a `case` in tools/lx: the top-level dispatch (2-space indent) or the
    case inside function `func` (4-space indent)."""
    if func:
        m = re.search(rf"^{func}\(\) \{{\n(.*?)^\}}", text, re.M | re.S)
        body, pat = (m.group(1) if m else ""), r"^    ([a-z][a-z|-]*)\)"
    else:
        body, pat = text, r"^  ([a-z][a-z|-]*)\) "
    return {label for m in re.finditer(pat, body, re.M) for label in m.group(1).split("|")}


def _early_suites(text):
    """Suites cmd_test dispatches before its case (`[[ $suite == name ]] && ...`)."""
    m = re.search(r"^cmd_test\(\) \{\n(.*?)^\}", text, re.M | re.S)
    return set(re.findall(r"\[\[ \$suite == ([a-z][a-z-]*) \]\]", m.group(1))) if m else set()


def agent_docs(root):
    """Docs agents act on: root guides, skills, top-level docs/ and suite READMEs."""
    files = [root / n for n in ("AGENTS.md", "CLAUDE.md", "README.md")]
    files += sorted((root / ".agent/skills").glob("*/SKILL.md"))
    files += sorted((root / "docs").glob("*.md"))
    files += sorted((root / "tests").glob("*/README.md")) + sorted((root / "tests").glob("*/*/README.md"))
    return [f for f in files if f.is_file()]


def _link_resolver(root):
    """A predicate on paths: in a git work tree, a path resolves when git tracks it (a
    file, a directory holding tracked files, or a submodule and what is inside it),
    since that is all a CI checkout has; elsewhere, when it exists."""
    if not (root / ".git").exists():
        return lambda path: path.exists()
    code, out = _git(root, "ls-files")
    tracked = set(out.splitlines()) if code == 0 else set()
    known = tracked | {str(a) for f in tracked for a in Path(f).parents}

    def resolves(path):
        try:
            rel = path.resolve().relative_to(root.resolve())
        except ValueError:
            return path.exists()
        if str(rel) in known:
            return True
        return any(str(a) in tracked for a in rel.parents) and path.exists()
    return resolves


def check_docs(root):
    """Every `tools/lx <cmd> [<arg>]` in the agent docs names a real command (and, for
    test/sync/build, a real suite, subcommand or preset); every relative link resolves
    to a file git tracks."""
    lx = root / "tools/lx"
    if not lx.exists():
        return []
    text = lx.read_text()
    commands = _case_labels(text)
    args = {"test": _case_labels(text, "cmd_test") | _early_suites(text), "sync": _case_labels(text, "cmd_sync"),
            "build": _case_labels(text, "upstream_preset")}
    resolves = _link_resolver(root)
    probs = []
    for doc in agent_docs(root):
        rel = doc.relative_to(root)
        body = doc.read_text(errors="replace")
        for m in LX_CALL.finditer(body):
            cmd, arg = m.group(1), m.group(2)
            if cmd not in commands:
                probs.append(f"{rel}: '{m.group(0)}' is not a tools/lx command")
            elif arg and cmd in args and arg not in args[cmd]:
                probs.append(f"{rel}: '{m.group(0)}': '{arg}' is not a tools/lx {cmd} choice")
        for link in MD_LINK.findall(body):
            if re.match(r"^[a-z]+:", link) or link.startswith("#"):
                continue
            target = re.sub(r"(#.*|:\d+)$", "", link)
            if not resolves(doc.parent / target):
                probs.append(f"{rel}: broken link '{link}'")
    return probs


def check_coverage(root):
    """Tests named in sync/coverage.md exist: `Suite.name` in tests/, `capi/<test>` in
    tests/capi (LX_TEST), `golden/<case>` dirs."""
    path = root / "sync/coverage.md"
    if not path.exists():
        return []
    text = path.read_text()
    sources = "".join(p.read_text(errors="replace") for p in (root / "tests").rglob("*.cpp")) \
        if (root / "tests").exists() else ""
    probs = []
    for suite, name in re.findall(r"`([A-Z][A-Za-z0-9]*)\.([A-Za-z0-9_]+)`", text):
        if not re.search(rf"\bTEST(?:_F|_P)?\s*\(\s*{suite}\s*,\s*{name}\s*\)", sources):
            probs.append(f"sync/coverage.md: no test {suite}.{name} in tests/")
    capi = root / "tests/capi"
    c_sources = "".join(p.read_text(errors="replace") for p in capi.rglob("*.c")) if capi.exists() else ""
    for name in re.findall(r"`capi/([a-z0-9_]+)`", text):
        if not re.search(rf"\bLX_TEST\(\s*{name}\s*\)", c_sources):
            probs.append(f"sync/coverage.md: no C test {name} in tests/capi/")
    for case in re.findall(r"`golden/([a-z0-9-]+)`", text):
        if not (root / "tests/golden/cases" / case).is_dir():
            probs.append(f"sync/coverage.md: no golden case {case} in tests/golden/cases/")
    return probs


def check_workflows(root):
    """Workflows default to `shell: bash`, which GitHub runs with -eo pipefail: without it
    `tools/lx check | tee log` passes whatever lx check returns. ci.yml saves its caches on
    every event: a pull request cannot save to main's, so without its own each push is cold."""
    probs = []
    for wf in sorted((root / ".github/workflows").glob("*.yml")):
        if not re.search(r"^defaults:\n  run:\n    shell: bash\s*$", wf.read_text(), re.M):
            probs.append(f"{wf.relative_to(root)}: no `defaults: run: shell: bash` (pipelines would ignore failures)")
    ci = root / ".github/workflows/ci.yml"
    for step in re.split(r"^ +- ", ci.read_text(), flags=re.M) if ci.exists() else []:
        if "uses: actions/cache/save@" in step and re.search(r"^ *if:.*github\.event_name", step, re.M):
            probs.append(f"{ci.relative_to(root)}: cache save conditioned on github.event_name "
                         "(pull requests would build cold on every push)")
    return probs


CHECKS = [check_pin, check_exclusions, check_patches, check_api_includes, check_ascii, check_deps,
          check_mirrors, check_flaky, check_ports, check_own_port, check_docs, check_coverage, check_workflows]


def check_all(root):
    root = Path(root)
    probs = []
    for c in CHECKS:
        probs.extend(c(root))
    return probs


def _count(root, rel, sub, suffixes):
    base = root / "upstream" / sub
    total = [p for p in base.rglob("*") if p.is_file() and p.suffix in suffixes] if base.exists() else []
    excluded = set()
    for entry, _ in read_exclusions(root / rel):
        target = root / "upstream" / entry.rstrip("/")
        if target.is_dir():
            excluded.update(p for p in target.rglob("*") if p.is_file() and p.suffix in suffixes)
        elif target.exists() and target.suffix in suffixes:
            excluded.add(target)
    return len(excluded), len(total)


def summary(root):
    root = Path(root)
    se, st = _count(root, "sync/exclude-src.txt", "src", {".cpp", ".h"})
    te, tt = _count(root, "sync/exclude-tests.txt", "test", {".cpp"})
    budget = int(read_env(root).get("PATCH_BUDGET", "0"))
    return (f"src excluded {se}/{st} files, tests excluded {te}/{tt} files, "
            f"patches {patch_count(root)}/{budget}")


def parity_summary(root):
    root = Path(root)
    te, tt = _count(root, "sync/exclude-tests.txt", "test", {".cpp"})
    return f"parity: files included {tt - te}/{tt}, excluded {te}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=Path(__file__).resolve().parents[2])
    args = ap.parse_args()
    probs = check_all(args.root)
    for p in probs:
        print(f"drift: {p}")
    print(f"drift: {summary(args.root)}")
    print(parity_summary(args.root))
    print("drift: OK" if not probs else f"drift: {len(probs)} problem(s)")
    return 1 if probs else 0


if __name__ == "__main__":
    sys.exit(main())
