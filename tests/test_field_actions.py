"""Execute the production game/menu field actions as a native C program."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class FieldActionsTests(unittest.TestCase):
    def test_chest_opener_selection_cancel_and_results(self):
        self.run_harness(["chest_menu.c"], "chest_menu_test.c", "chest menu checks=")

    def test_inventory_spells_and_menu(self):
        self.run_harness(["game.c", "menu.c"], "field_actions_test.c", "field actions checks=")

    def test_distinct_entrance_and_exit_procedures(self):
        self.run_harness(["asset.c"], "field_routes_test.c", "field route checks=")

    def test_full_inventory_and_skill_capacity(self):
        self.run_harness(["game.c", "menu.c"], "field_capacity_test.c", "field capacity checks=")

    def test_retail_skill_progression(self):
        self.run_harness(["game.c"], "field_skill_growth_test.c", "field skill growth checks=")

    def test_scene_pickups_encounters_and_rewards(self):
        self.run_harness(["game.c"], "field_scene_progress_test.c", "scene progress checks=")

    def run_harness(self, sources, harness, success):
        sources = list(sources)
        if "game.c" in sources:
            sources.append("sword.c")
            sources.append("combo.c")
        if "menu.c" in sources:
            sources.append("sword_menu.c")
            sources.append("chest_menu.c")
        compiler = shutil.which("gcc")
        if not compiler:
            self.skipTest("host GCC is required for the C behavior harness")
        with tempfile.TemporaryDirectory(prefix="pal3-field-") as directory:
            executable = Path(directory) / "field-actions.exe"
            command = [compiler, "-std=gnu11", "-O2", "-flto",
                       "-ffunction-sections", "-fdata-sections", "-Wno-attributes",
                       "-Wall", "-Wextra", "-Werror", "-Wno-pointer-to-int-cast",
                       "-I", str(ROOT / "platform"), "-I", str(ROOT / "include"),
                       *[str(ROOT / "src" / source) for source in sources],
                       str(ROOT / "tests" / harness),
                       "-Wl,--gc-sections", "-o", str(executable)]
            built = subprocess.run(command, text=True, capture_output=True)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(executable)], text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn(success, result.stdout)


if __name__ == "__main__":
    unittest.main()
