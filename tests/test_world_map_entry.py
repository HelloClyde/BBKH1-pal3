"""Exercise ordinary flight unlocks and the shared authored world-map entry."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class WorldMapEntryTests(unittest.TestCase):
    def test_flight_gates_and_asset_failures(self):
        compiler = shutil.which('gcc')
        if not compiler:
            self.skipTest('host GCC is required')
        with tempfile.TemporaryDirectory(prefix='pal3-worldmap-') as directory:
            executable = Path(directory) / 'entry.exe'
            build = subprocess.run([compiler, '-std=gnu11', '-O2', '-flto',
                '-ffunction-sections', '-fdata-sections', '-Wno-attributes',
                '-I', str(ROOT / 'platform'), '-I', str(ROOT / 'include'),
                str(ROOT / 'tests/world_map_entry_test.c'),
                '-Wl,--gc-sections', '-o', str(executable)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            result = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('world map entry checks=10', result.stdout)


if __name__ == '__main__':
    unittest.main()
