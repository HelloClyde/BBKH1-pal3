from pathlib import Path
import itertools,shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class PartialOcclusionTests(unittest.TestCase):
    def test_q16_subtraction_crossings_and_original_shaders(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        for capacity,selection in itertools.product((128,8192),('bbox','coverage-distance')):
            with self.subTest(capacity=capacity,selection=selection),tempfile.TemporaryDirectory(prefix='pal3-partial-') as directory:
                exe=Path(directory)/'probe.exe'
                command=[cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                    '-fno-strict-aliasing','-DH1PAL3_NATIVE=1',f'-DPAL3_COMMUTE_CAPACITY={capacity}',
                    '-Wno-pointer-to-int-cast','-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                    str(ROOT/'tests/partial_occlusion_test.c'),'-Wl,--gc-sections','-o',str(exe)]
                if selection=='coverage-distance':command.extend(['-DPAL3_PARTIAL_COVERAGE_SCORE=1','-DPAL3_PARTIAL_DISTANCE_SCORE=1'])
                built=subprocess.run(command,capture_output=True,text=True)
                self.assertEqual(built.returncode,0,built.stdout+built.stderr)
                checked=subprocess.run([str(exe)],capture_output=True,text=True)
                self.assertEqual(checked.returncode,0,checked.stdout+checked.stderr)
                self.assertIn('325 complete color/depth buffers',checked.stdout)
                print(capacity,selection,checked.stdout.strip())
if __name__=='__main__':unittest.main()
