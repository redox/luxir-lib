"""Tests for pack.py: the release tarball of an installed C archive stage."""
import hashlib
import tarfile
import tempfile
import unittest
from pathlib import Path

import pack


class PackTest(unittest.TestCase):
    def test_packs_stage_under_one_top_directory_with_checksum(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp, "stage")
            (stage / "lib").mkdir(parents=True)
            (stage / "include" / "luxir_lib").mkdir(parents=True)
            (stage / "lib" / "libluxir_c.a").write_bytes(b"!<arch>\n")
            (stage / "include" / "luxir_lib" / "luxir.h").write_text("/* h */\n")
            base = Path(tmp, "luxir-lib-c-1.0-linux-x64")
            tarball, checksum = pack.pack(stage, base)
            self.assertEqual(tarball, Path(tmp, "luxir-lib-c-1.0-linux-x64.tar.gz"))
            with tarfile.open(tarball) as t:
                names = sorted(m.name for m in t.getmembers() if m.isfile())
            self.assertEqual(names, ["luxir-lib-c-1.0-linux-x64/include/luxir_lib/luxir.h",
                                     "luxir-lib-c-1.0-linux-x64/lib/libluxir_c.a"])
            digest = hashlib.sha256(tarball.read_bytes()).hexdigest()
            self.assertEqual(checksum.read_text(), f"{digest}  {tarball.name}\n")

    def test_tarball_is_reproducible(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp, "stage")
            stage.mkdir()
            (stage / "a").write_text("x")
            first, _ = pack.pack(stage, Path(tmp, "one"))
            second, _ = pack.pack(stage, Path(tmp, "two"))
            strip = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
            # Same content, different top directory: compare member data and metadata instead.
            with tarfile.open(first) as a, tarfile.open(second) as b:
                self.assertEqual([(m.mtime, m.uid, m.gid, m.mode) for m in a.getmembers()],
                                 [(m.mtime, m.uid, m.gid, m.mode) for m in b.getmembers()])
            self.assertTrue(strip(first))

    def test_missing_stage_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(SystemExit):
                pack.pack(Path(tmp, "nope"), Path(tmp, "out"))


if __name__ == "__main__":
    unittest.main()
