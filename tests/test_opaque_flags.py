from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class OpacityFlagTests(unittest.TestCase):
    def test_actual_dispatch_opacity_contract_and_no_allocation(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-opacity-flags-') as d:
            exe=Path(d)/'probe.exe'
            command=[cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                '-DH1PAL3_NATIVE=1','-Wno-pointer-to-int-cast','-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                str(ROOT/'src/memory.c'),str(ROOT/'tests/opaque_flags_test.c'),'-Wl,--gc-sections','-o',str(exe)]
            built=subprocess.run(command,capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            run=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(run.returncode,0,run.stdout+run.stderr)
            self.assertIn('240 full color/depth dispatch comparisons',run.stdout)
            print(run.stdout.strip())
if __name__=='__main__':unittest.main()
