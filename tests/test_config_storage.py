from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ConfigStorageTests(unittest.TestCase):
    def test_data_directory_and_legacy_recovery(self):
        cc = shutil.which('gcc')
        if not cc:
            self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-config-storage-') as folder:
            exe = Path(folder) / 'test.exe'
            command = [cc, '-std=gnu11', '-O2', '-Wall', '-Wextra', '-Werror',
                       '-DH1PAL3_NATIVE=1', '-DPAL3_CPU_MHZ=408',
                       '-I', str(ROOT / 'platform'), '-I', str(ROOT / 'include'),
                       str(ROOT / 'tests/config_storage_test.c'), '-o', str(exe)]
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('config storage PASS', result.stdout)
            print(result.stdout.strip())


if __name__ == '__main__':
    unittest.main()
