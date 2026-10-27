"""Check the real renderer's native viewport, widescreen projection and UI input."""
from pathlib import Path
import shutil, subprocess, tempfile, unittest
ROOT=Path(__file__).resolve().parents[1]

class ViewportTests(unittest.TestCase):
    def test_native_rendering_and_ui_alignment(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-viewport-') as tmp:
            exe=Path(tmp)/'viewport.exe'
            result=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections',
                '-fdata-sections','-DH1PAL3_NATIVE=1','-Wall','-Wextra','-Werror',
                '-Wno-attributes','-Wno-pointer-to-int-cast','-I',str(ROOT/'platform'),
                '-I',str(ROOT/'include'),str(ROOT/'tests/viewport_test.c'),str(ROOT/'src/nav.c'),
                '-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            result=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)

if __name__=='__main__':unittest.main()
