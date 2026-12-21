"""tools/lx itself, run with the system bash (3.2 on macOS) and `echo` as the container
engine, so the docker command it would run is printed instead of executed."""
import os
import subprocess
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
        self.assertEqual(r.stdout.strip(), "container-release -DLUXIR_LIB_TESTS=OFF -DLUXIR_JEMALLOC=OFF "
                         "-DCMAKE_CXX_FLAGS_RELEASE=-O3 -g1 -DNDEBUG -ftrivial-auto-var-init=uninitialized")


if __name__ == "__main__":
    unittest.main()
