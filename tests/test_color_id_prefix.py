from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class ColorIdPrefixTests(unittest.TestCase):
    def test_exact_opaque_prefix_and_barriers(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-color-id-') as directory:
            for capacity,adaptive in ((4,0),(8192,0),(8192,1)):
                exe=Path(directory)/f'prefix-{capacity}-{adaptive}.exe'
                result=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                    '-fno-strict-aliasing','-DH1PAL3_NATIVE=1',f'-DPAL3_COLOR_ID_CAPACITY={capacity}',
                    f'-DPAL3_COLOR_ID_ADAPTIVE={adaptive}',
                    '-Wno-pointer-to-int-cast','-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                    str(ROOT/'tests/color_id_prefix_test.c'),'-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
                self.assertEqual(result.returncode,0,result.stdout+result.stderr)
                checked=subprocess.run([str(exe)],capture_output=True,text=True)
                self.assertEqual(checked.returncode,0,checked.stdout+checked.stderr)
                self.assertIn(f'{855 if adaptive else 850} full-buffer draws',checked.stdout)
                print(checked.stdout.strip())
if __name__=='__main__':unittest.main()
