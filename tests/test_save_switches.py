"""Run production save serialization and maze state storage on the host."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SaveSwitchTests(unittest.TestCase):
    def test_full_game_state_capacity_and_legacy_saves(self):
        compiler = shutil.which("gcc")
        if not compiler:
            self.skipTest("host GCC is required for the C behavior harness")
        with tempfile.TemporaryDirectory(prefix="pal3-save-") as directory:
            executable = Path(directory) / "save-switches.exe"
            command = [compiler, "-std=gnu11", "-O2", "-flto",
                       "-ffunction-sections", "-fdata-sections", "-Wno-attributes",
                       "-Wall", "-Wextra", "-Werror",
                       "-I", str(ROOT / "platform"), "-I", str(ROOT / "include"),
                       str(ROOT / "src/game.c"),
                       str(ROOT / "src/sword.c"),
                       str(ROOT / "src/save_preview.c"),
                       str(ROOT / "tests/save_switches_test.c"),
                       "-Wl,--gc-sections", "-o", str(executable)]
            built = subprocess.run(command, text=True, capture_output=True)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(executable)], text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("save switch checks=", result.stdout)


if __name__ == "__main__":
    unittest.main()
