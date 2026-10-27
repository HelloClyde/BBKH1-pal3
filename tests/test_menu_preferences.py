from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class MenuPreferenceTests(unittest.TestCase):
    def test_v1_settings_migrate_and_volume_roundtrips(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-menu-config-') as tmp:
            exe=Path(tmp)/'test.exe'
            result=subprocess.run([cc,'-std=gnu11','-O2','-Wall','-Wextra','-Werror','-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),str(ROOT/'tests/menu_preferences_test.c'),'-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            result=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
if __name__=='__main__':unittest.main()
