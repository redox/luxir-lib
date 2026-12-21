"""tools/lx itself, run with the system bash (3.2 on macOS) and `echo` as the container
engine, so the docker command it would run is printed instead of executed."""
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def lx(*args, **env_overrides):
    env = dict(os.environ, CONTAINER_ENGINE="echo", **env_overrides)
    env.pop("LUXIR_LIB_IN_IMAGE", None)
    return subprocess.run(["/bin/bash", str(ROOT / "tools/lx"), *args], env=env,
                          capture_output=True, text=True)


@unittest.skipIf(Path("/opt/vcpkg/installed").exists(), "inside the dev image lx runs directly")
class LxTest(unittest.TestCase):
    def test_test_without_extra_args_reaches_the_image(self):
        r = lx("test", "api")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("tools/lx test api --preset dev --", r.stdout)

    def test_extra_args_pass_through(self):
        r = lx("test", "parity", "--shard", "1/2", "--", "--gtest_filter=A.b")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("tools/lx test parity --preset dev --shard 1/2 -- --gtest_filter=A.b", r.stdout)

    def test_build_without_args_reaches_the_image(self):
        r = lx("build")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("tools/lx build", r.stdout)


class LxPresetTest(unittest.TestCase):
    def test_dist_preset_maps_to_release(self):
        r = lx("preset", "dist", LX_HOST_OS="Linux")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertTrue(r.stdout.startswith("container-release -DLUXIR_LIB_TESTS=OFF -DLUXIR_JEMALLOC=OFF "
                                            "-DCMAKE_CXX_FLAGS_RELEASE=-O3 -g1 -DNDEBUG -ftrivial-auto-var-init=uninitialized "),
                        r.stdout)

    def test_linux_dist_builds_position_independent(self):
        out = lx("preset", "dist", LX_HOST_OS="Linux").stdout
        triplet = {"arm64": "arm64-linux-luxir-v8", "aarch64": "arm64-linux-luxir-v8"}.get(os.uname().machine,
                                                                                         "x64-linux-luxir-v2")
        self.assertIn("-DCMAKE_POSITION_INDEPENDENT_CODE=ON", out)
        self.assertIn(f"-DVCPKG_TARGET_TRIPLET={triplet}-pic", out)
        self.assertIn(f"-DVCPKG_HOST_TRIPLET={triplet}-pic", out)
        self.assertRegex(out, r"-DVCPKG_INSTALLED_DIR=/luxir-lib-cache/pic/deps-[a-z0-9]+-[0-9a-f]{12}/installed")
        self.assertRegex(out, r"-DLUXIR_LIB_PIC_RUNTIME=/luxir-lib-cache/pic/runtime-[a-z0-9]+-[0-9a-f]{12}")


class LxMacosTest(unittest.TestCase):
    def test_darwin_macos_dist_preset(self):
        r = lx("preset", "macos-dist", LX_HOST_OS="Darwin", LX_VCPKG_ROOT="/x/vcpkg")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout.strip(), "macos-release -DLUXIR_LIB_TESTS=OFF -DLUXIR_JEMALLOC=OFF "
                         "-DCMAKE_CXX_FLAGS_RELEASE=-O3 -g1 -DNDEBUG -ftrivial-auto-var-init=uninitialized "
                         "-DCMAKE_TOOLCHAIN_FILE=/x/vcpkg/scripts/buildsystems/vcpkg.cmake "
                         "-DVCPKG_INSTALLED_DIR=/x/vcpkg/installed-native-release")

    def test_vcpkg_in_home_is_found(self):
        with tempfile.TemporaryDirectory() as home:
            (Path(home) / "vcpkg" / ".git").mkdir(parents=True)
            env = {k: v for k, v in os.environ.items() if k != "LX_VCPKG_ROOT"}
            env.update(CONTAINER_ENGINE="echo", HOME=home, LX_HOST_OS="Darwin")
            r = subprocess.run(["/bin/bash", str(ROOT / "tools/lx"), "preset", "macos-dist"], env=env,
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn(f"-DCMAKE_TOOLCHAIN_FILE={home}/vcpkg/scripts/buildsystems/vcpkg.cmake", r.stdout)

    def test_setup_names_the_baseline_checkout(self):
        with tempfile.TemporaryDirectory() as root:
            subprocess.run(["git", "init", "-q", root], check=True)
            r = lx("setup", LX_HOST_OS="Darwin", LX_VCPKG_ROOT=root)
            self.assertEqual(r.returncode, 1)
            self.assertIn(f"git -C {root} checkout --detach", r.stdout)

    def test_macos_dist_needs_macos(self):
        r = lx("build", "macos-dist", LX_HOST_OS="Linux")
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("runs on macOS", r.stdout + r.stderr)

    def test_setup_on_linux_needs_nothing(self):
        r = lx("setup", LX_HOST_OS="Linux")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("dev image", r.stdout)

    def test_setup_on_macos_without_vcpkg_prints_the_commands(self):
        r = lx("setup", LX_HOST_OS="Darwin", LX_VCPKG_ROOT="/nonexistent/vcpkg")
        self.assertEqual(r.returncode, 1)
        self.assertIn("sudo git clone https://github.com/microsoft/vcpkg.git /nonexistent/vcpkg", r.stdout)
        self.assertIn("sudo chown", r.stdout)


if __name__ == "__main__":
    unittest.main()
