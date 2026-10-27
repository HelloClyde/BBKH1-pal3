from pathlib import Path
import os,shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class RenderQualityTests(unittest.TestCase):
    def test_texture_centres_alpha_and_stable_edges(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-quality-') as d:
            exe=Path(d)/'test.exe'
            built=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                '-DH1PAL3_NATIVE=1','-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                str(ROOT/'tests/render_quality_test.c'),'-Wl,--gc-sections','-o',str(exe)],text=True,capture_output=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            result=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertIn('stable bounded edges passed',result.stdout)
if __name__=='__main__':unittest.main()
