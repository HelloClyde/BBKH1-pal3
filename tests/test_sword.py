"""Run the real sword calculation, transaction and inventory code."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SwordTests(unittest.TestCase):
    def test_purification_transaction_and_retail_rules(self):
        self.run_harness("sword_test.c", [], "sword checks=")

    def test_menu_preview_cancel_confirm_and_touch(self):
        self.run_harness("sword_menu_test.c", ["sword_menu.c"], "sword menu checks=")

    def run_harness(self, harness, extra_sources, success):
        compiler = shutil.which("gcc")
        if not compiler:
            self.skipTest("host GCC is required for the C behavior harness")
        with tempfile.TemporaryDirectory(prefix="pal3-sword-") as directory:
            executable = Path(directory) / "sword.exe"
            command = [compiler, "-std=gnu11", "-O2", "-flto",
                       "-ffunction-sections", "-fdata-sections", "-Wno-attributes",
                       "-Wall", "-Wextra", "-Werror",
                       "-I", str(ROOT / "platform"), "-I", str(ROOT / "include"),
                       str(ROOT / "src/game.c"), str(ROOT / "src/sword.c"),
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
