from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class UITextTests(unittest.TestCase):
    def test_retail_glyph_coverage_half_cells_and_bounds(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        generated=ROOT/'private/generated'
        if not (generated/'pal3_menu_font.inc').is_file():
            self.skipTest('Generate the retail UI font with tools/generate_private_ui.py first')
        with tempfile.TemporaryDirectory(prefix='pal3-ui-text-') as directory:
            exe=Path(directory)/'test.exe'
            built=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                '-DH1PAL3_NATIVE=1','-I',str(generated),'-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                str(ROOT/'tests/ui_text_test.c'),'-Wl,--gc-sections','-o',str(exe)],text=True,capture_output=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            run=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(run.returncode,0,run.stdout+run.stderr)
            self.assertIn('UTF-8 bounds passed',run.stdout)
if __name__=='__main__':unittest.main()
