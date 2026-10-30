from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class TileUVTests(unittest.TestCase):
    def test_full_fraction_carry_wrap_and_render(self):
        self.run_variant([])
    def test_specialized_disjoint_buffer_variant(self):
        self.run_variant(['-DPAL3_TILE_UV_SPECIALIZE=1','-DPAL3_TILE_UV_UNROLL=4'])
    def run_variant(self,extra):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-tile-uv-') as directory:
            exe=Path(directory)/'probe.exe'
            command=[cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',*extra,
                '-fno-strict-aliasing','-DH1PAL3_NATIVE=1','-Wno-pointer-to-int-cast',
                '-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),str(ROOT/'tests/tile_uv_accum_test.c'),
                '-Wl,--gc-sections','-o',str(exe)]
            built=subprocess.run(command,capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            checked=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(checked.returncode,0,checked.stdout+checked.stderr)
            self.assertIn('300 full-buffer color/depth comparisons passed',checked.stdout)
            print(checked.stdout.strip())
if __name__=='__main__':unittest.main()
