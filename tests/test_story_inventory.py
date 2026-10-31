"""Exercise retail story item removal against the actual inventory API."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class StoryInventoryTests(unittest.TestCase):
    def test_duplicate_story_consumption_keeps_trading_strict(self):
        compiler = shutil.which('gcc')
        if not compiler:
            self.skipTest('host GCC is required')
        with tempfile.TemporaryDirectory(prefix='pal3-story-inventory-') as directory:
            executable = Path(directory) / 'inventory.exe'
            build = subprocess.run([compiler, '-std=gnu11', '-O2', '-flto',
                '-ffunction-sections', '-fdata-sections', '-Wno-attributes',
                '-I', str(ROOT / 'platform'), '-I', str(ROOT / 'include'),
                str(ROOT / 'tests/story_inventory_test.c'), str(ROOT / 'src/game.c'),
                '-Wl,--gc-sections', '-o', str(executable)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            result = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('story inventory checks=', result.stdout)


if __name__ == '__main__':
    unittest.main()
