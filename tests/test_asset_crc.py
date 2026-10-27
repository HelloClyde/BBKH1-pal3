from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class AssetCrcTests(unittest.TestCase):
    def test_exact_checksum_and_corruption(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-crc-') as folder:
            exe=Path(folder)/'test.exe'
            built=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                '-DH1PAL3_NATIVE=1','-Wno-pointer-to-int-cast','-I',str(ROOT/'include'),
                '-I',str(ROOT/'platform'),str(ROOT/'tests/asset_crc_test.c'),'-Wl,--gc-sections',
                '-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            result=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertIn('compatibility and corruption checks passed',result.stdout)
if __name__=='__main__':unittest.main()
