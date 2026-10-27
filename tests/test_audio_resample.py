from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class ResampleTests(unittest.TestCase):
    def test_rate_and_batch_continuity(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-resample-') as folder:
            exe=Path(folder)/'test.exe'
            result=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                '-Wno-pointer-to-int-cast','-Wno-int-to-pointer-cast',
                '-I',str(ROOT/'platform'),'-I',str(ROOT.parent/'vendor/h1-sdk/sdk/include'),
                str(ROOT/'tests/audio_resample_test.c'),'-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            result=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertIn('384000 samples',result.stdout)
if __name__=='__main__':unittest.main()
