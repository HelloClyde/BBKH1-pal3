from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]

class ResourcePathTests(unittest.TestCase):
    def test_read_alias_preserves_drive_and_gbk(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-resource-path-') as tmp:
            exe=Path(tmp)/'test.exe'
            cmd=[cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections','-DH1PAL3_NATIVE=1',
                '-Wall','-Wextra','-Werror','-Wno-pointer-to-int-cast','-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                str(ROOT/'tests/resource_path_test.c'),'-Wl,--gc-sections','-o',str(exe)]
            p=subprocess.run(cmd,capture_output=True,text=True);self.assertEqual(p.returncode,0,p.stdout+p.stderr)
            p=subprocess.run([str(exe)],capture_output=True,text=True);self.assertEqual(p.returncode,0,p.stdout+p.stderr)
            self.assertIn('GBK, A/B pinning, read-only and missing cases passed',p.stdout);print(p.stdout.strip())

if __name__=='__main__':unittest.main()
