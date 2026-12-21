"""Unit tests for the prelink and archive-check tooling. No compiler needed."""
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_archive  # noqa: E402
import prelink  # noqa: E402

RUNTIME = {"libstdc++.a": "/gcc/libstdc++.a", "libgcc.a": "/gcc/libgcc.a", "libgcc_eh.a": "/gcc/libgcc_eh.a"}


def ld_command(commands):
    return next(c for c in commands if Path(c[0]).name == "ld")


def elf_with_symbols(bindings):
    """A minimal ELF64 LE relocatable: header, one .symtab, section header table."""
    syms = bytes(24)  # the null symbol
    for bind in bindings:
        syms += struct.pack("<IBBHQQ", 0, (bind << 4) | 1, 0, 0, 0, 0)
    symtab_off = 64
    shoff = symtab_off + len(syms)
    ident = b"\x7fELF" + bytes([2, 1, 1]) + bytes(9)
    header = ident + struct.pack("<HHIQQQIHHHHHH", 1, 0xB7, 1, 0, 0, shoff, 0, 64, 0, 0, 64, 2, 0)
    null_sh = bytes(64)
    symtab_sh = struct.pack("<IIQQQQIIQQ", 0, 2, 0, 0, symtab_off, len(syms), 0, 1, 8, 24)
    return header + syms + null_sh + symtab_sh


class PrelinkTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        (self.dir / "libzstd.a").write_bytes(b"!<arch>\n")
        self.argv = ["g++", "-O2", "a.o", "-o", "bin/x", "libfoo.a", "-Wl,-u,scalable_malloc",
                     f"-L{self.dir}", "-lzstd", "-lpthread", "-Wl,--start-group", "libbar.a", "-Wl,--end-group"]

    def tearDown(self):
        self.tmp.cleanup()

    def test_exports_from_header(self):
        text = ("#define LUXIR_OK 0\n"
                "/* luxir_gone(void) is not here */\n"
                "// luxir_also_gone(void)\n"
                "typedef struct { void* ctx; } luxir_reader;\n"
                "int luxir_open(void);\n"
                "int luxir_open(void);\n")
        self.assertEqual(prelink.exports_from_header(text), ["luxir_open"])

    def test_plan_linux_keeps_archives_and_anchors(self):
        cmds = prelink.plan_prelink(self.argv, "linux", ["luxir_open"], RUNTIME, "out/libx.a")
        ld = ld_command(cmds)
        inputs = [a for a in ld if a in ("a.o", "libfoo.a", str(self.dir / "libzstd.a"), "libbar.a")]
        self.assertEqual(inputs, ["a.o", "libfoo.a", str(self.dir / "libzstd.a"), "libbar.a"])
        joined = " ".join(ld)
        self.assertIn("-u scalable_malloc", joined)
        self.assertIn("-u luxir_open", joined)
        self.assertIn("--force-group-allocation", ld)
        self.assertEqual(ld[-3:], ["/gcc/libstdc++.a", "/gcc/libgcc.a", "/gcc/libgcc_eh.a"])
        for flag in ("-lpthread", "-O2", "-Wl,--start-group", "bin/x"):
            self.assertNotIn(flag, ld)
        names = [Path(c[0]).name for c in cmds]
        self.assertEqual(names, ["ld", "python3", "objcopy", "ar"])
        self.assertIn("--keep-global-symbol=luxir_open", cmds[2])
        self.assertEqual(cmds[3][:3], ["ar", "rcs", "out/libx.a"])

    def test_plan_macos_underscores_and_no_gcc_eh(self):
        cmds = prelink.plan_prelink(self.argv, "macos", ["luxir_open"], RUNTIME, "out/libx.a")
        ld = ld_command(cmds)
        joined = " ".join(ld)
        self.assertIn("-u _scalable_malloc", joined)
        self.assertIn("-u _luxir_open", joined)
        self.assertIn("-exported_symbols_list", ld)
        self.assertNotIn("/gcc/libgcc_eh.a", ld)
        self.assertEqual([Path(c[0]).name for c in cmds], ["ld", "ar"])

    def test_plan_expands_response_files(self):
        rsp = self.dir / "link.rsp"
        rsp.write_text("libfoo.a -lzstd\n")
        argv = ["g++", "a.o", "-o", "bin/x", f"@{rsp}", f"-L{self.dir}"]
        ld = ld_command(prelink.plan_prelink(argv, "linux", [], RUNTIME, "out/libx.a"))
        self.assertIn("libfoo.a", ld)
        self.assertIn(str(self.dir / "libzstd.a"), ld)

    def test_ununique_rewrites_bindings(self):
        path = self.dir / "x.o"
        path.write_bytes(elf_with_symbols([10, 0]))
        self.assertEqual(prelink.ununique(str(path)), 1)
        data = path.read_bytes()
        first, second = data[64 + 24 + 4], data[64 + 48 + 4]
        self.assertEqual(first >> 4, 1)
        self.assertEqual(second >> 4, 0)

    def test_ununique_rejects_non_elf(self):
        path = self.dir / "x.txt"
        path.write_text("not an object\n")
        with self.assertRaises(ValueError):
            prelink.ununique(str(path))

    def test_defined_globals_parses_both_formats(self):
        gnu = ("\nall.o:\n0000000000000c90 T luxir_open\n0000000000000000 u _ZNSs4nposE\n"
               "                 U malloc\n")
        macho = "0000000000000498 T _luxir_open\n                 U _malloc\n"
        self.assertEqual(check_archive.defined_globals(gnu), {"luxir_open", "_ZNSs4nposE"})
        self.assertEqual(check_archive.defined_globals(macho, macho=True), {"luxir_open"})


if __name__ == "__main__":
    unittest.main()
