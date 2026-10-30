from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class RawOpaqueTests(unittest.TestCase):
    def test_runtime_mode_file_validation(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-raw-mode-') as d:
            exe=Path(d)/'mode.exe'
            built=subprocess.run([cc,'-std=gnu11','-O2',str(ROOT/'tests/raw_runtime_file_test.c'),'-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            checked=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(checked.returncode,0,checked.stdout+checked.stderr)
            self.assertIn('9 cases passed',checked.stdout)
            print(checked.stdout.strip())
    def test_wrapping_clipping_depth_and_selection(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-raw-opaque-') as d:
            for ratio in (0,2):
                exe=Path(d)/f'raw-{ratio}.exe'
                built=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                    '-fno-strict-aliasing','-DH1PAL3_NATIVE=1',f'-DPAL3_MAP_RAW_RATIO={ratio}',
                    '-Wno-pointer-to-int-cast','-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                    str(ROOT/'tests/raw_opaque_test.c'),'-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
                self.assertEqual(built.returncode,0,built.stdout+built.stderr)
                checked=subprocess.run([str(exe)],capture_output=True,text=True)
                self.assertEqual(checked.returncode,0,checked.stdout+checked.stderr)
                self.assertIn('600 half and 240 triangle full-buffer comparisons passed',checked.stdout)
                print(checked.stdout.strip())
if __name__=='__main__':unittest.main()
