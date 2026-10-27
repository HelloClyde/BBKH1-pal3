from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class SavePreviewTests(unittest.TestCase):
    def test_scene_pixels_persist_and_reject_corrupt_or_stale_previews(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-preview-') as tmp:
            exe=Path(tmp)/'test.exe'
            build=subprocess.run([cc,'-std=gnu11','-O2','-Wall','-Wextra','-Werror','-DH1PAL3_NATIVE',
                '-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),str(ROOT/'src/save_preview.c'),
                str(ROOT/'tests/save_preview_test.c'),'-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(build.returncode,0,build.stdout+build.stderr)
            run=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(run.returncode,0,run.stdout+run.stderr)
if __name__=='__main__':unittest.main()
