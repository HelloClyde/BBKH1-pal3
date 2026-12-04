"""Resolve both retail LoadAct receivers without changing their poses."""
from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class ActionPreloadTests(unittest.TestCase):
    def test_scene_and_party_action_prefetch(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-prefetch-')as folder:
            exe=Path(folder)/'test.exe'
            r=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                '-Wno-attributes','-Wall','-Wextra','-Werror','-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),
                str(ROOT/'tests/action_preload_test.c'),str(ROOT/'src/game.c'),'-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(r.returncode,0,r.stdout+r.stderr)
            r=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(r.returncode,0,r.stdout+r.stderr)
            self.assertIn('action preload checks=',r.stdout)
            print(r.stdout.strip())
if __name__=='__main__':unittest.main()
