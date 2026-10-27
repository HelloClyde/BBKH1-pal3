"""Compile the production camera reader and exercise malformed byte sections."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ComboCameraTests(unittest.TestCase):
    def test_actual_camera_reader(self):
        compiler = shutil.which('gcc')
        if not compiler:
            self.skipTest('host GCC is required')
        with tempfile.TemporaryDirectory(prefix='pal3-combo-camera-') as directory:
            exe = Path(directory) / 'camera-test.exe'
            build = subprocess.run([compiler, '-std=gnu11', '-O2', '-DH1PAL3_NATIVE=1',
                '-Wall', '-Wextra', '-Werror', '-Wno-attributes',
                '-I', str(ROOT / 'platform'), '-I', str(ROOT / 'include'),
                str(ROOT / 'tests/combo_camera_test.c'), '-o', str(exe)],
                capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn('combo camera checks=', run.stdout)
            print(run.stdout.strip())
            # Optional licensed bake coverage never replaces the malformed fixtures.
            samples = ROOT / 'build/reports/original-effect-research/combo-camera-section.bin'
            if samples.exists():
                run = subprocess.run([str(exe), str(samples)], capture_output=True, text=True)
                self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
                print('original ' + run.stdout.strip())


if __name__ == '__main__':
    unittest.main()
