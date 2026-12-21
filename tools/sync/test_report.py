"""Unit tests for tools/sync/report.py on a synthetic two-commit upstream repo."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import report  # noqa: E402


def git(cwd, *args):
    return subprocess.run(["git", "-C", str(cwd), "-c", "user.email=t@t", "-c", "user.name=t", *args],
                          check=True, capture_output=True, text=True).stdout.strip()


class Repo:
    """A luxir-lib-shaped tree whose upstream/ has commits `old` and `new`."""

    def __init__(self, tmp):
        self.root = Path(tmp)
        self.up = self.root / "upstream"
        self.write("upstream/src/luxir/server/GRPCServer.h", "// grpc\n")
        self.write("upstream/src/luxir/server/GRPCServer.cpp", '#include "GRPCServer.h"\n')
        self.write("upstream/src/luxir/index/IndexWriter.cpp", "// writer\n")
        self.write("upstream/CMakeLists.txt", "project(Luxir VERSION 0.2.0)\n")
        self.write("sync/exclude-src.txt",
                   "src/luxir/server/GRPCServer.cpp  # transport\nsrc/luxir/server/GRPCServer.h  # transport\n")
        self.write("sync/exclude-tests.txt", "# none\n")
        git(self.up, "init", "-q")
        git(self.up, "add", "-A")
        git(self.up, "commit", "-qm", "old")
        self.old = git(self.up, "rev-parse", "HEAD")

    def write(self, rel, text):
        p = self.root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)

    def commit(self, msg="new"):
        git(self.up, "add", "-A")
        git(self.up, "commit", "-qm", msg)
        self.new = git(self.up, "rev-parse", "HEAD")
        return self.new


class ReportTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.r = Repo(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def classified(self):
        changes = report.changed_files(self.r.root, self.r.old, self.r.new)
        return report.classify(changes, report.read_exclusions(self.r.root))

    def test_added_src_file_reported_as_compiled(self):
        self.r.write("upstream/src/luxir/index/Merger.cpp", "// new\n")
        self.r.commit()
        c = self.classified()
        self.assertIn("A src/luxir/index/Merger.cpp", c["src_compiled"])
        self.assertEqual(c["src_excluded"], [])

    def test_excluded_file_change_reported_as_excluded(self):
        self.r.write("upstream/src/luxir/server/GRPCServer.cpp", '#include "GRPCServer.h"\n// more\n')
        self.r.commit()
        c = self.classified()
        self.assertIn("M src/luxir/server/GRPCServer.cpp", c["src_excluded"])
        self.assertEqual(c["src_compiled"], [])

    def test_new_include_of_excluded_header_flagged(self):
        self.r.write("upstream/src/luxir/index/IndexWriter.cpp",
                     '// writer\n#include "luxir/server/GRPCServer.h"\n')
        self.r.commit()
        found = report.new_coupling(self.r.root, self.r.old, self.r.new,
                                    report.excluded_headers(self.r.root))
        self.assertEqual(found, [("src/luxir/index/IndexWriter.cpp", "src/luxir/server/GRPCServer.h")])

    def test_include_inside_excluded_file_not_flagged(self):
        self.r.write("upstream/src/luxir/server/GRPCServer.cpp", '#include "GRPCServer.h"\n#include "GRPCServer.h"\n')
        self.r.commit()
        self.assertEqual(report.new_coupling(self.r.root, self.r.old, self.r.new,
                                             report.excluded_headers(self.r.root)), [])

    def test_cmake_change_reported(self):
        self.r.write("upstream/CMakeLists.txt", "project(Luxir VERSION 0.3.0)\n")
        self.r.commit()
        self.assertIn("M CMakeLists.txt", self.classified()["build"])

    def test_report_markdown_counts_commits(self):
        self.r.write("upstream/src/luxir/index/Merger.cpp", "// new\n")
        self.r.commit("add merger")
        md = report.render(self.r.root, self.r.old, self.r.new)
        self.assertIn("1 commits", md)
        self.assertIn("add merger", md)
        self.assertIn("would be compiled", md)

    def test_no_drift_at_pin(self):
        self.assertIn("0 commits behind", report.render(self.r.root, self.r.old, self.r.old))


if __name__ == "__main__":
    unittest.main()
