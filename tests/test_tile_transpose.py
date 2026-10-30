from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class TileTransposeTests(unittest.TestCase):
    def test_content_sampling_budget_and_cleanup(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-transpose-') as d:
            for budget in (1024*1024,40960):
                exe=Path(d)/f'probe-{budget}.exe'
                command=[cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                    '-DH1PAL3_NATIVE=1','-Wno-pointer-to-int-cast',f'-DPAL3_TILE_TRANSPOSE_BUDGET={budget}',
                    '-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),str(ROOT/'src/memory.c'),
                    str(ROOT/'tests/tile_transpose_test.c'),'-Wl,--gc-sections','-o',str(exe)]
                built=subprocess.run(command,capture_output=True,text=True)
                self.assertEqual(built.returncode,0,built.stdout+built.stderr)
                run=subprocess.run([str(exe)],capture_output=True,text=True)
                self.assertEqual(run.returncode,0,run.stdout+run.stderr)
                self.assertIn('320 exact color/depth renders; budget, reserve and cleanup passed',run.stdout)
                print(run.stdout.strip())
if __name__=='__main__':unittest.main()
