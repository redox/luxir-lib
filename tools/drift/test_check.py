"""Tests for tools/drift/check.py. Run: python3 -m unittest discover -s tools/drift"""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check  # noqa: E402


def git(cwd, *args):
    subprocess.run(["git", "-C", str(cwd), *args], check=True, capture_output=True)


class Tree:
    """A minimal fake luxir-lib checkout with a fake upstream git repo."""

    def __init__(self, tmp):
        self.root = Path(tmp)
        up = self.root / "upstream"
        (up / "src/luxir/server").mkdir(parents=True)
        (up / "src/luxir/server/HttpServer.cpp").write_text("// http\n")
        (up / "src/luxir/index").mkdir(parents=True)
        (up / "src/luxir/index/IndexWriter.h").write_text("// writer\n")
        (up / "test/basic_tests").mkdir(parents=True)
        (up / "test/basic_tests/HttpApiTest.cpp").write_text("// test\n")
        (up / "deps").mkdir()
        (up / "deps/vcpkg.json").write_text(json.dumps(
            {"dependencies": ["tbb", {"name": "grpc", "features": ["codegen"]}]}))
        git(up, "init", "-q")
        git(up, "-c", "user.email=t@t", "-c", "user.name=t", "add", "-A")
        git(up, "-c", "user.email=t@t", "-c", "user.name=t", "commit", "-qm", "init")
        sha = subprocess.run(["git", "-C", str(up), "rev-parse", "HEAD"], check=True,
                             capture_output=True, text=True).stdout.strip()
        (self.root / "sync").mkdir()
        self.write("sync/upstream.env", f"UPSTREAM_COMMIT={sha}\nPATCH_BUDGET=0\n")
        self.write("sync/exclude-src.txt", "# header\nsrc/luxir/server/HttpServer.cpp  # HTTP transport\n")
        self.write("sync/exclude-tests.txt", "test/basic_tests/HttpApiTest.cpp  # drives HTTP server\n")
        self.write("sync/deps-dropped.txt", "grpc  # gRPC transport only\n")
        self.write("vcpkg.json", json.dumps({"dependencies": ["tbb"]}))
        self.write("tests/api/EngineTest.cpp", '#include <luxir_lib/engine.h>\n#include "TestDir.h"\n')

    def write(self, rel, text):
        p = self.root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)

    def problems(self):
        return check.check_all(self.root)


class CheckTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.t = Tree(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def assertProblem(self, needle):
        probs = self.t.problems()
        self.assertTrue(any(needle in p for p in probs), f"no problem containing {needle!r} in {probs}")

    def test_clean_tree_passes(self):
        self.assertEqual(self.t.problems(), [])

    def test_missing_reason_fails(self):
        self.t.write("sync/exclude-src.txt", "src/luxir/server/HttpServer.cpp\n")
        self.assertProblem("no reason")

    def test_nonexistent_excluded_path_fails(self):
        self.t.write("sync/exclude-tests.txt", "test/basic_tests/Gone.cpp  # removed\n")
        self.assertProblem("does not exist upstream")

    def test_dirty_submodule_fails(self):
        (self.t.root / "upstream/src/luxir/index/IndexWriter.h").write_text("// edited\n")
        self.assertProblem("upstream/ has local modifications")

    def test_pin_mismatch_fails(self):
        self.t.write("sync/upstream.env", "UPSTREAM_COMMIT=deadbeef\nPATCH_BUDGET=0\n")
        self.assertProblem("pin mismatch")

    def test_patch_budget_exceeded_fails(self):
        self.t.write("patches/0001-fix.patch", "--- a\n+++ b\n")
        self.assertProblem("patch budget")

    def test_patches_readme_does_not_count(self):
        self.t.write("patches/README.md", "Last resort only.\n")
        self.assertEqual(self.t.problems(), [])

    def test_api_test_includes_private_header_fails(self):
        self.t.write("tests/api/Bad.cpp", '#include "luxir/index/IndexWriter.h"\n')
        self.assertProblem("tests/api/Bad.cpp")

    def test_api_internal_tests_may_include_upstream(self):
        self.t.write("tests/api/internal/Link.cpp", '#include "luxir/server/LuxirNode.h"\n')
        self.assertEqual(self.t.problems(), [])

    def test_non_ascii_in_our_sources_fails(self):
        self.t.write("src/engine.cpp", "// caf\u00e9 \u2014 dash\n")
        self.assertProblem("non-ASCII")

    def test_non_ascii_in_upstream_ignored(self):
        self.t.write("build/x.cpp", "\u2014\n")
        self.assertEqual(self.t.problems(), [])

    def test_dropped_dep_accounting(self):
        self.t.write("sync/deps-dropped.txt", "")
        self.assertProblem("grpc")

    def test_dep_both_taken_and_dropped_fails(self):
        self.t.write("sync/deps-dropped.txt", "grpc  # x\ntbb  # y\n")
        self.assertProblem("both")

    def test_summary_counts(self):
        s = check.summary(self.t.root)
        self.assertIn("src excluded 1/", s)
        self.assertIn("tests excluded 1/", s)
        self.assertIn("patches 0/0", s)


if __name__ == "__main__":
    unittest.main()
