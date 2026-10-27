"""Exercise real PAK directory lookup, I/O cost, corruption and cleanup."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

class BundleIndexTests(unittest.TestCase):
    def test_lookup(self):
        compiler = shutil.which('gcc')
        if not compiler:
            self.skipTest('host GCC is required')
        with tempfile.TemporaryDirectory(prefix='pal3-bundle-') as directory:
            executable = Path(directory) / 'bundle.exe'
            result = subprocess.run([compiler, '-std=gnu11', '-O2', '-flto',
                '-ffunction-sections', '-fdata-sections', '-Wno-attributes',
                '-Wall', '-Wextra', '-Werror', '-Wno-pointer-to-int-cast', '-I', str(ROOT / 'platform'),
                '-I', str(ROOT / 'include'), str(ROOT / 'tests/bundle_index_test.c'),
                '-Wl,--gc-sections', '-o', str(executable)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertRegex(result.stdout, r'bundle index checks=\d+')

if __name__ == '__main__':
    unittest.main()
