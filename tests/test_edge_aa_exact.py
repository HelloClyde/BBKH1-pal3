from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ExactEdgeAATests(unittest.TestCase):
    def test_all_channel_averages_and_full_buffers(self):
        cc = shutil.which('gcc')
        if not cc:
            self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-exact-aa-') as directory:
            exe = Path(directory) / 'probe.exe'
            command = [cc, '-std=gnu11', '-O2', '-flto', '-ffunction-sections',
                       '-fdata-sections', '-fno-strict-aliasing', '-DH1PAL3_NATIVE=1',
                       '-Wno-pointer-to-int-cast', '-I', str(ROOT/'include'),
                       '-I', str(ROOT/'platform'), str(ROOT/'tests/edge_aa_exact_test.c'),
                       '-Wl,--gc-sections', '-o', str(exe)]
            built = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stdout+built.stderr)
            checked = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(checked.returncode, 0, checked.stdout+checked.stderr)
            self.assertIn('60 full-buffer comparisons', checked.stdout)


if __name__ == '__main__':
    unittest.main()
