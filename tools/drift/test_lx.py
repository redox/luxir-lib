"""tools/lx itself, run with the system bash (3.2 on macOS) and `echo` as the container
engine, so the docker command it would run is printed instead of executed."""
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def lx(*args, **env_overrides):
    env = dict(os.environ, CONTAINER_ENGINE="echo", LX_FETCH_SOURCES="0", **env_overrides)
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

    def test_shard_is_for_parity_only(self):
        r = lx("test", "api", "--shard", "1/2")
        self.assertEqual(r.returncode, 2)
        self.assertIn("--shard is for parity", r.stderr)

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
            env.update(CONTAINER_ENGINE="echo", LX_FETCH_SOURCES="0", HOME=home, LX_HOST_OS="Darwin")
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


@unittest.skipIf(Path("/opt/vcpkg/installed").exists(), "inside the dev image lx runs directly")
class LxFreshCloneTest(unittest.TestCase):
    """A clone made without --recurse-submodules, and without upstream's fetched sources."""

    def git(self, *args, cwd):
        subprocess.run(["git", "-c", "protocol.file.allow=always", "-c", "user.name=t", "-c", "user.email=t@t",
                        *args], cwd=cwd, check=True, capture_output=True)

    def test_build_fills_in_submodules_and_upstream_sources(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            hpp, up, top = tmp / "hpp", tmp / "up", tmp / "top"
            for repo in (hpp, up, top):
                repo.mkdir()
                self.git("init", "-q", cwd=repo)
            (hpp / "proto.h").write_text("")
            self.git("add", ".", cwd=hpp); self.git("commit", "-qm", "hpp", cwd=hpp)
            (up / "deps").mkdir()
            # Upstream's fetch script stands in for the FastPFOR clone.
            (up / "deps/fetch_sources.sh").write_text(
                "cd \"$(dirname \"$0\")\"; mkdir -p FastPFOR/.git; echo fetched > FastPFOR/marker\n")
            self.git("submodule", "add", "-q", str(hpp), "deps/hpp-proto", cwd=up)
            self.git("add", ".", cwd=up); self.git("commit", "-qm", "up", cwd=up)
            for f in ("tools/lx", "sync/upstream.env"):
                (top / f).parent.mkdir(parents=True, exist_ok=True)
                (top / f).write_text((ROOT / f).read_text())
            self.git("submodule", "add", "-q", str(up), "upstream", cwd=top)
            self.git("add", ".", cwd=top); self.git("commit", "-qm", "top", cwd=top)
            clone = tmp / "clone"
            self.git("clone", "-q", str(top), str(clone), cwd=tmp)
            env = dict(os.environ, CONTAINER_ENGINE="echo", LX_FETCH_SOURCES="1", GIT_CONFIG_COUNT="1",
                       GIT_CONFIG_KEY_0="protocol.file.allow", GIT_CONFIG_VALUE_0="always",
                       LUXIR_LIB_CACHE_DIR=str(tmp / "cache"))
            env.pop("LUXIR_LIB_IN_IMAGE", None)
            r = subprocess.run(["/bin/bash", str(clone / "tools/lx"), "build"], env=env,
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertTrue((clone / "upstream/deps/hpp-proto/proto.h").exists(), r.stdout + r.stderr)
            self.assertEqual((clone / "upstream/deps/FastPFOR/marker").read_text(), "fetched\n")
            self.assertIn("tools/lx build", r.stdout)


if __name__ == "__main__":
    unittest.main()
