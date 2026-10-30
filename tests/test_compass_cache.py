from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class CompassCacheTests(unittest.TestCase):
    def test_rotated_art_and_live_alpha_are_pixel_identical(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-compass-cache-') as folder:
            synthetic=Path(folder)/'synthetic';synthetic.mkdir()
            colors=[(i*173+29)&65535 for i in range(4096)]
            alpha=[(0,1,2,127,128,254,255)[(i+i//64)%7] for i in range(4096)]
            (synthetic/'pal3_field_art.inc').write_text('static const u16 field_compass_pixels[4096]={'+','.join(map(str,colors))+'};\n'+
                'static const u8 field_compass_alpha[4096]={'+','.join(map(str,alpha))+'};\n')
            for art in (synthetic,ROOT/'private/generated'):
                if not (art/'pal3_field_art.inc').is_file():continue
                with self.subTest(art=art.name):
                    exe=Path(folder)/('probe-'+art.name+'.exe')
                    built=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                        '-DH1PAL3_NATIVE=1','-Wno-pointer-to-int-cast','-I',str(art),'-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                        str(ROOT/'tests/compass_cache_test.c'),'-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
                    self.assertEqual(built.returncode,0,built.stdout+built.stderr)
                    run=subprocess.run([str(exe)],capture_output=True,text=True)
                    self.assertEqual(run.returncode,0,run.stdout+run.stderr)
                    self.assertIn('780 complete RGB565 frames match',run.stdout)
if __name__=='__main__':unittest.main()
