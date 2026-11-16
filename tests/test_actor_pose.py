import os,shutil,subprocess,tempfile,unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
class ActorPoseTest(unittest.TestCase):
    def test_rotation_has_no_motion_magnitude_scale(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(dir=ROOT/'build') as tmp:
            exe=Path(tmp)/'pose.exe';env=os.environ.copy()
            r=subprocess.run([cc,'-O2','-Iinclude','-Iplatform',
                'tests/actor_pose_test.c','-o',str(exe)],cwd=ROOT,env=env,capture_output=True,text=True)
            self.assertEqual(r.returncode,0,r.stdout+r.stderr)
            r=subprocess.run([str(exe)],env=env,capture_output=True,text=True)
            self.assertEqual(r.returncode,0,r.stdout+r.stderr);print(r.stdout.strip())
if __name__=='__main__':unittest.main()
