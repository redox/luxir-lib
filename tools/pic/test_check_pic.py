"""tools/pic/check-pic.sh: accepts position-independent archives, rejects the rest.

Needs an ELF toolchain: runs in the dev image (tools/lx shell), skipped elsewhere.
"""
import platform
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

CHECK = Path(__file__).resolve().parent / "check-pic.sh"

# Like libstdc++'s c++locale.o: a hidden reference to __dso_handle, which crtbeginS.o
# defines in every shared library.
DSO_HANDLE = """
extern void* __dso_handle __attribute__((visibility("hidden")));
void* handle(void) { return &__dso_handle; }
"""
EXTERNAL_DATA = """
extern int counter;
int* where(void) { return &counter; }
"""


@unittest.skipUnless(platform.system() == "Linux" and shutil.which("gcc"), "needs an ELF gcc")
class CheckPicTest(unittest.TestCase):
    def archive(self, source, *flags):
        d = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, d)
        (d / "a.c").write_text(source)
        subprocess.run(["gcc", "-c", "-O2", *flags, "-o", str(d / "a.o"), str(d / "a.c")], check=True)
        subprocess.run(["ar", "rcs", str(d / "liba.a"), str(d / "a.o")], check=True)
        return d / "liba.a"

    def check(self, archive):
        return subprocess.run(["bash", str(CHECK), str(archive)], capture_output=True, text=True)

    def test_pic_archive_using_dso_handle_passes(self):
        r = self.check(self.archive(DSO_HANDLE, "-fPIC"))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_non_pic_archive_fails(self):
        r = self.check(self.archive(EXTERNAL_DATA, "-fno-pic", "-mcmodel=small" if platform.machine() == "x86_64" else "-fno-pie"))
        self.assertNotEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("not position-independent", r.stdout)


if __name__ == "__main__":
    unittest.main()
