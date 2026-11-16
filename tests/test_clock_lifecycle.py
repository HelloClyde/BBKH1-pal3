import os,shutil,subprocess,tempfile,unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
class ClockLifecycleTest(unittest.TestCase):
    def test_pcm_stop_restore_and_failure_ownership(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(dir=ROOT/'build') as tmp:
            exe=Path(tmp)/'clock.exe';env=os.environ.copy()
            cmd=[cc,'-O2','-Iinclude','-Iplatform','-Isdk/sdk/include',
                'tests/clock_lifecycle_test.c','-o',str(exe)]
            r=subprocess.run(cmd,cwd=ROOT,env=env,capture_output=True,text=True);self.assertEqual(r.returncode,0,r.stdout+r.stderr)
            r=subprocess.run([str(exe)],cwd=ROOT,env=env,capture_output=True,text=True);self.assertEqual(r.returncode,0,r.stdout+r.stderr)
            print(r.stdout.strip())
if __name__=='__main__':unittest.main()
