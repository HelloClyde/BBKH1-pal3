from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class CommuteOrderTests(unittest.TestCase):
    def test_exact_bounds_order_barriers_and_capacity(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        for capacity,plane,cull in ((32,0,0),(128,0,0),(128,1,0),(128,0,1)):
            with self.subTest(capacity=capacity,plane=plane,cull=cull),tempfile.TemporaryDirectory(prefix='pal3-commute-') as directory:
                exe=Path(directory)/'probe.exe'
                command=[cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                    '-fno-strict-aliasing','-DH1PAL3_NATIVE=1',f'-DPAL3_COMMUTE_CAPACITY={capacity}',
                    f'-DPAL3_COMMUTE_PLANE_PROOF={plane}',
                    f'-DPAL3_COMMUTE_CULL_ONLY={cull}',
                    '-Wno-pointer-to-int-cast','-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                    str(ROOT/'tests/commute_order_test.c'),'-Wl,--gc-sections','-o',str(exe)]
                built=subprocess.run(command,capture_output=True,text=True)
                self.assertEqual(built.returncode,0,built.stdout+built.stderr)
                checked=subprocess.run([str(exe)],capture_output=True,text=True)
                self.assertEqual(checked.returncode,0,checked.stdout+checked.stderr)
                self.assertIn('122 complete color/depth comparisons',checked.stdout)
                print(checked.stdout.strip())
if __name__=='__main__':unittest.main()
