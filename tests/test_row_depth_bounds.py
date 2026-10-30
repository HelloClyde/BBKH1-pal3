from pathlib import Path
import shutil, subprocess, tempfile, unittest

ROOT = Path(__file__).resolve().parents[1]

class RowBoundsTests(unittest.TestCase):
    def test_exact_sequence_and_bounds(self):
        cc = shutil.which('gcc')
        if not cc:
            self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-row-bounds-') as directory:
            exe = Path(directory)/'bounds.exe'
            built = subprocess.run([cc, '-std=gnu11', '-O2', '-flto', '-ffunction-sections',
                '-fdata-sections', '-fno-strict-aliasing', '-DH1PAL3_NATIVE=1',
                '-Wno-pointer-to-int-cast', '-I', str(ROOT/'include'), '-I', str(ROOT/'platform'),
                str(ROOT/'tests/row_depth_bounds_test.c'), '-Wl,--gc-sections', '-o', str(exe)],
                capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stdout+built.stderr)
            checked = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(checked.returncode, 0, checked.stdout+checked.stderr)
            self.assertIn('1056 full color/depth draws', checked.stdout)
            print(checked.stdout.strip())

if __name__ == '__main__':
    unittest.main()
