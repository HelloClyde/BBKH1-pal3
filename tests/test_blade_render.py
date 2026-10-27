"""Exercise retail blade blending through the actual renderer on host C."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[1]

class BladeRenderTests(unittest.TestCase):
    def test_actual_blade_renderer(self):
        compiler = shutil.which('gcc')
        if not compiler:
            self.skipTest('host GCC is required')
        with tempfile.TemporaryDirectory(prefix='pal3-blade-render-') as directory:
            exe = Path(directory) / 'blade.exe'
            result = subprocess.run([compiler,'-std=gnu11','-O2','-flto',
                '-ffunction-sections','-fdata-sections','-DH1PAL3_NATIVE=1',
                '-Wall','-Wextra','-Werror','-Wno-attributes','-Wno-pointer-to-int-cast',
                '-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),
                str(ROOT/'tests/blade_render_test.c'),'-Wl,--gc-sections','-o',str(exe)],
                capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            result=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertIn('blade renderer checks=',result.stdout)
            print(result.stdout.strip())

if __name__=='__main__':unittest.main()
