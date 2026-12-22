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


# A ci.yml with one job that saves a cache under the given condition.
CI_SAVE = """on: pull_request
defaults:
  run:
    shell: bash
jobs:
  a:
    steps:
      - name: Save ccache
        if: %s
        uses: actions/cache/save@v4
        with:
          key: k
      - if: github.event_name == 'push'
        run: "true"
"""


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

    def _blob(self, rel):
        return subprocess.run(["git", "-C", str(self.t.root / "upstream"), "rev-parse", f"HEAD:{rel}"],
                              check=True, capture_output=True, text=True).stdout.strip()

    def test_current_mirror_passes(self):
        blob = self._blob("test/basic_tests/HttpApiTest.cpp")
        self.t.write("tests/parity/support/Main.cpp", f"// mirrors: test/basic_tests/HttpApiTest.cpp @ {blob}\n")
        self.assertEqual(self.t.problems(), [])

    def test_stale_mirror_fails(self):
        self.t.write("tests/parity/support/Main.cpp", "// mirrors: test/basic_tests/HttpApiTest.cpp @ " + "0" * 40 + "\n")
        self.assertProblem("stale mirror")

    def test_mirror_of_missing_upstream_file_fails(self):
        self.t.write("tests/parity/support/Main.cpp", "// mirrors: test/nope.cpp @ " + "0" * 40 + "\n")
        self.assertProblem("does not exist upstream")

    def _upstream_commit(self, rel, text):
        up = self.t.root / "upstream"
        self.t.write(f"upstream/{rel}", text)
        git(up, "-c", "user.email=t@t", "-c", "user.name=t", "add", "-A")
        git(up, "-c", "user.email=t@t", "-c", "user.name=t", "commit", "-qm", "add")
        sha = subprocess.run(["git", "-C", str(up), "rev-parse", "HEAD"], check=True,
                             capture_output=True, text=True).stdout.strip()
        self.t.write("sync/upstream.env", f"UPSTREAM_COMMIT={sha}\nPATCH_BUDGET=0\n")

    def test_flaky_entry_for_existing_test_passes(self):
        self._upstream_commit("test/basic_tests/GateTest.cpp", "TEST_F(GateTest, latency) {}\n")
        self.t.write("sync/flaky-tests.txt", "GateTest.latency  # timing under shared CPUs\n")
        self.assertEqual(self.t.problems(), [])

    def test_flaky_entry_for_missing_test_fails(self):
        self.t.write("sync/flaky-tests.txt", "GateTest.gone  # timing\n")
        self.assertProblem("no such upstream test")

    def test_flaky_entry_without_reason_fails(self):
        self._upstream_commit("test/basic_tests/GateTest.cpp", "TEST(GateTest, latency) {}\n")
        self.t.write("sync/flaky-tests.txt", "GateTest.latency\n")
        self.assertProblem("has no reason")

    def test_ports_copy_identical(self):
        self._upstream_commit("deps/ports/faiss/portfile.cmake", "# faiss port\n")
        self.assertProblem("vcpkg/ports/faiss/portfile.cmake: missing copy")
        self.t.write("vcpkg/ports/faiss/portfile.cmake", "# faiss port, edited\n")
        self.assertProblem("vcpkg/ports/faiss/portfile.cmake: differs from upstream")
        self.t.write("vcpkg/ports/faiss/portfile.cmake", "# faiss port\n")
        self.assertEqual(self.t.problems(), [])

    def test_stale_port_copy_fails(self):
        self.t.write("vcpkg/ports/gone/portfile.cmake", "# removed upstream\n")
        self.assertProblem("vcpkg/ports/gone: no longer an upstream port")

    def test_own_port_is_not_a_copy(self):
        self.t.write("vcpkg/ports/luxir-lib/portfile.cmake", "# ours\n")
        self.assertEqual(self.t.problems(), [])

    def _port(self, version="0.2.0", deps=("tbb",)):
        env = (self.t.root / "sync/upstream.env").read_text()
        self.t.write("sync/upstream.env", env + "UPSTREAM_VERSION=0.2.0\n")
        port = {"name": "luxir-lib", "version": version, "dependencies": list(deps) +
                [{"name": "vcpkg-cmake", "host": True}, {"name": "vcpkg-cmake-config", "host": True}]}
        self.t.write("vcpkg/ports/luxir-lib/vcpkg.json", json.dumps(port))

    def test_port_matching_manifest_passes(self):
        self._port()
        self.assertEqual(self.t.problems(), [])

    def test_port_version_must_track_upstream(self):
        self._port(version="0.1.0")
        self.assertProblem("port version 0.1.0 != UPSTREAM_VERSION 0.2.0")

    def test_port_dependencies_must_match_manifest(self):
        self._port(deps=("tbb", "zlib"))
        self.assertProblem("port dependencies differ from vcpkg.json")

    FAKE_LX = """#!/usr/bin/env bash
upstream_preset() {
  case $1 in
    dev) echo container-debug ;;
    asan) echo container-asan ;;
  esac
}
cmd_test() {
  case $suite in
    api|golden)
      run ;;
    parity)
      run ;;
  esac
}
cmd_sync() {
  case $sub in
    ports) exec ports ;;
    status|report) exec report ;;
  esac
}
case $cmd in
  check) cmd_check ;;
  test) cmd_test "$@" ;;
  sync) cmd_sync "$@" ;;
esac
"""

    def test_agents_md_commands_exist(self):
        self.t.write("tools/lx", self.FAKE_LX)
        self.t.write("AGENTS.md", "Run `tools/lx check`, `tools/lx test api`, `tools/lx sync report REF`.\n"
                                  "See [the env](sync/upstream.env).\n")
        self.assertEqual(self.t.problems(), [])

    def test_unknown_lx_command_in_docs_fails(self):
        self.t.write("tools/lx", self.FAKE_LX)
        self.t.write(".agent/skills/x/SKILL.md", "Run `tools/lx frobnicate`.\n")
        self.assertProblem("tools/lx frobnicate")

    def test_unknown_test_suite_in_docs_fails(self):
        self.t.write("tools/lx", self.FAKE_LX)
        self.t.write("AGENTS.md", "Run `tools/lx test fuzz`.\n")
        self.assertProblem("tools/lx test fuzz")

    def test_suite_dispatched_before_the_case_is_a_choice(self):
        lx = self.FAKE_LX.replace("cmd_test() {\n  case $suite in",
                                  "cmd_test() {\n  [[ $suite == capi-consumer ]] && { host; return; }\n  case $suite in")
        self.t.write("tools/lx", lx)
        self.t.write("AGENTS.md", "Run `tools/lx test capi-consumer`.\n")
        self.assertEqual(self.t.problems(), [])

    def test_broken_doc_link_fails(self):
        self.t.write("tools/lx", self.FAKE_LX)
        self.t.write("docs/testing.md", "See [arch](architecture.md#layers) and [web](https://x.y).\n")
        self.assertProblem("docs/testing.md: broken link 'architecture.md#layers'")

    def test_doc_link_to_untracked_file_fails(self):
        # CI checks out only tracked files: a link that resolves locally to an untracked
        # or ignored file is broken there.
        self.t.write("tools/lx", self.FAKE_LX)
        self.t.write("docs/testing.md", "See [c](consumers/x.md), [d](consumers/) and [a](architecture.md).\n")
        self.t.write("docs/architecture.md", "# a\n")
        self.t.write("docs/consumers/x.md", "# untracked\n")
        git(self.t.root, "init", "-q")
        git(self.t.root, "add", "tools/lx", "docs/testing.md", "docs/architecture.md")
        probs = self.t.problems()
        self.assertIn("docs/testing.md: broken link 'consumers/x.md'", probs)
        self.assertIn("docs/testing.md: broken link 'consumers/'", probs)
        self.assertFalse(any("architecture.md" in p for p in probs), probs)

    def test_coverage_names_existing_tests(self):
        self.t.write("tests/api/internal/ShimTest.cpp", "TEST(ShimTest, FollowerRefusesToStart) {}\n")
        self.t.write("tests/golden/cases/basic-match/request.json", "{}\n")
        self.t.write("sync/coverage.md", "| a | b | exposed | `ShimTest.FollowerRefusesToStart`, `golden/basic-match` |\n")
        self.assertEqual(self.t.problems(), [])

    def test_coverage_naming_missing_test_fails(self):
        self.t.write("sync/coverage.md", "| a | b | exposed | `EngineTest.Gone`, `golden/nope` |\n")
        self.assertProblem("sync/coverage.md: no test EngineTest.Gone")
        self.assertProblem("sync/coverage.md: no golden case nope")

    def test_coverage_names_existing_c_tests(self):
        self.t.write("tests/capi/test_x.c", "LX_TEST(test_open_info) {}\n")
        self.t.write("sync/coverage.md", "| a | b | exposed | `capi/test_open_info` |\n")
        self.assertEqual(self.t.problems(), [])

    def test_coverage_naming_missing_c_test_fails(self):
        self.t.write("sync/coverage.md", "| a | b | exposed | `capi/test_gone` |\n")
        self.assertProblem("sync/coverage.md: no C test test_gone in tests/capi/")

    def test_workflow_without_bash_default_fails(self):
        self.t.write(".github/workflows/x.yml", "on: push\njobs:\n  a:\n    steps:\n      - run: a | tee b\n")
        self.assertProblem(".github/workflows/x.yml: no `defaults: run: shell: bash`")

    def test_ci_cache_saved_only_on_push_fails(self):
        self.t.write(".github/workflows/ci.yml", CI_SAVE % "always() && github.event_name == 'push'")
        self.assertProblem(".github/workflows/ci.yml: cache save conditioned on github.event_name")

    def test_ci_cache_saved_on_every_event_passes(self):
        self.t.write(".github/workflows/ci.yml", CI_SAVE % "always() && steps.build.outcome != 'skipped'")
        self.assertEqual(self.t.problems(), [])

    def test_workflow_with_bash_default_passes(self):
        self.t.write(".github/workflows/x.yml", "on: push\ndefaults:\n  run:\n    shell: bash\njobs: {}\n")
        self.assertEqual(self.t.problems(), [])

    def test_summary_counts(self):
        s = check.summary(self.t.root)
        self.assertIn("src excluded 1/", s)
        self.assertIn("tests excluded 1/", s)
        self.assertIn("patches 0/0", s)

    def test_parity_summary_counts(self):
        self.assertEqual(check.parity_summary(self.t.root), "parity: files included 0/1, excluded 1")


if __name__ == "__main__":
    unittest.main()
