from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class ActorUvCompatibilityTests(unittest.TestCase):
    def test_every_verified_hash_and_canonical_bypass(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-uv-') as d:
            exe=Path(d)/'test.exe'
            built=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                '-DH1PAL3_NATIVE=1','-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                str(ROOT/'tests/actor_uv_compat_test.c'),'-Wl,--gc-sections','-o',str(exe)],text=True,capture_output=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            result=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertIn('canonical and unknown',result.stdout)
if __name__=='__main__':unittest.main()
