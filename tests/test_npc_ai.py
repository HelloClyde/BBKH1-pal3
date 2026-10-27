"""Run actual NPC initialization and AI against the production NAV sampler."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class NpcAiTests(unittest.TestCase):
    def test_retail_npc_states_and_navigation(self):
        compiler = shutil.which("gcc")
        if not compiler:
            self.skipTest("host GCC is required")
        with tempfile.TemporaryDirectory(prefix="pal3-npc-") as directory:
            executable = Path(directory) / "npc.exe"
            built = subprocess.run([compiler, "-std=gnu11", "-O2", "-flto", "-DH1PAL3_NATIVE=1",
                "-ffunction-sections", "-fdata-sections", "-Wno-attributes",
                "-Wall", "-Wextra", "-Werror", "-Wno-pointer-to-int-cast",
                "-I", str(ROOT / "platform"), "-I", str(ROOT / "include"),
                str(ROOT / "tests/npc_ai_test.c"), str(ROOT / "src/nav.c"),
                "-Wl,--gc-sections", "-o", str(executable)], capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("npc AI checks=", result.stdout)


if __name__ == "__main__":
    unittest.main()
