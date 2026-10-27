"""Run the production combat effects and extra resource costs."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class CombatSpecialTests(unittest.TestCase):
    def test_gu_and_special_costs(self):
        self.run_harness("combat_special_test.c", [], "combat special checks=")

    def run_harness(self, harness, extra_sources, success):
        compiler = shutil.which("gcc")
        if not compiler:
            self.skipTest("host GCC is required for the C behavior harness")
        with tempfile.TemporaryDirectory(prefix="pal3-combat-special-") as directory:
            executable = Path(directory) / "combat-special.exe"
            command = [compiler, "-std=gnu11", "-O2", "-flto",
                       "-ffunction-sections", "-fdata-sections", "-Wno-attributes",
                       "-Wall", "-Wextra", "-Werror",
                       "-I", str(ROOT / "platform"), "-I", str(ROOT / "include"),
                       str(ROOT / "src/sword.c"),
                       *[str(ROOT / "src" / source) for source in extra_sources],
                       str(ROOT / "tests" / harness),
                       "-Wl,--gc-sections", "-o", str(executable)]
            built = subprocess.run(command, text=True, capture_output=True)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(executable)], text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn(success, result.stdout)


if __name__ == "__main__":
    unittest.main()
