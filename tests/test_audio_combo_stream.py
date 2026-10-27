"""Compile the actual decoder/mixer and verify both H1 and legacy output rates."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class AudioComboStreamTests(unittest.TestCase):
    def test_production_audio_streams(self):
        compiler = shutil.which('gcc')
        if not compiler:
            self.skipTest('host GCC is required')
        with tempfile.TemporaryDirectory(prefix='pal3-audio-combo-') as directory:
            for native in (True, False):
                with self.subTest(native=native):
                    exe = Path(directory) / ('native.exe' if native else 'legacy.exe')
                    args = [compiler, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                            '-Wno-attributes', '-I', str(ROOT / 'platform'),
                            '-I', str(ROOT / 'include')]
                    if native:
                        args.append('-DH1PAL3_NATIVE=1')
                    result = subprocess.run(args + [str(ROOT / 'tests/audio_combo_test.c'),
                        '-o', str(exe)], capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    result = subprocess.run([str(exe)], capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    self.assertIn('handles=0', result.stdout)
                    print(('H1 ' if native else '9588 ') + result.stdout.strip())


if __name__ == '__main__':
    unittest.main()
