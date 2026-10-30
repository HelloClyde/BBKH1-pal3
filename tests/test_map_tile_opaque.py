from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class OpaqueMapTileTests(unittest.TestCase):
    def test_checked_mip_contract_and_pixel_equivalence(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-opaque-tiles-') as d:
            exe=Path(d)/'probe.exe'
            built=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                '-DH1PAL3_NATIVE=1','-Wno-pointer-to-int-cast','-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                str(ROOT/'src/memory.c'),str(ROOT/'tests/map_tile_opaque_test.c'),'-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            run=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(run.returncode,0,run.stdout+run.stderr)
            self.assertIn('300 color/depth renders and both alpha fallbacks passed',run.stdout)
if __name__=='__main__':unittest.main()
