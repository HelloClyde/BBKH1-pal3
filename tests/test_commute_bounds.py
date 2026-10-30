from pathlib import Path
import os,shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class CheckedBoundsTests(unittest.TestCase):
    def test_checked_s32_matches_original_s64_bounds(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        env=dict(os.environ);env['PATH']=str(Path(cc).parent)+os.pathsep+env.get('PATH','')
        with tempfile.TemporaryDirectory(prefix='pal3-bounds-') as tmp:
            exe=Path(tmp)/'bounds.exe'
            command=[cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                '-fno-strict-aliasing','-DH1PAL3_NATIVE=1','-Wno-pointer-to-int-cast',
                '-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                str(ROOT/'tests/commute_bounds_test.c'),'-Wl,--gc-sections','-o',str(exe)]
            built=subprocess.run(command,env=env,capture_output=True,text=True,timeout=60)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            run=subprocess.run([str(exe)],capture_output=True,text=True,timeout=30)
            self.assertEqual(run.returncode,0,run.stdout+run.stderr)
            self.assertIn('comparisons passed',run.stdout);print(run.stdout.strip())
if __name__=='__main__':unittest.main()
