"""Compile and execute the production combo predicates and combat settlement."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ComboTests(unittest.TestCase):
    def test_retail_combos_and_sword_selection(self):
        compiler = shutil.which("gcc")
        if not compiler:
            self.skipTest("host GCC is required")
        with tempfile.TemporaryDirectory(prefix="pal3-combo-") as directory:
            exe = Path(directory) / "combo.exe"
            command = [compiler, "-std=gnu11", "-O2", "-flto",
                       "-ffunction-sections", "-fdata-sections", "-Wno-attributes",
                       "-Wall", "-Wextra", "-Werror", "-Wno-pointer-to-int-cast",
                       "-I", str(ROOT / "platform"), "-I", str(ROOT / "include"),
                       str(ROOT / "src/combo.c"), str(ROOT / "src/sword.c"),
                       str(ROOT / "tests/combo_test.c"),
                       "-Wl,--gc-sections", "-o", str(exe)]
            built = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("combo checks=", result.stdout)


if __name__ == "__main__":
    unittest.main()
