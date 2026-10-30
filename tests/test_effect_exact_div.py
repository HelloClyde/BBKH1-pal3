from pathlib import Path
import hashlib, shutil, subprocess, tempfile, unittest
ROOT=Path(__file__).resolve().parents[1]

class EffectExactDivisionTests(unittest.TestCase):
    def test_arithmetic_and_independent_original_quad_pipeline(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        reference=ROOT/'tests/reference/effect_original.c'
        self.assertEqual(hashlib.sha256(reference.read_bytes()).hexdigest(),
            'd1b15636262f1c6f495d15029b25fec88f54d9bf1d84b4d97cbcc0ae50ee54bd')
        with tempfile.TemporaryDirectory(prefix='pal3-effects-') as directory:
            folder=Path(directory);obj=folder/'original.o';exe=folder/'effects.exe'
            flags=[cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                   '-fno-strict-aliasing','-I',str(ROOT/'include'),'-I',str(ROOT/'platform')]
            built=subprocess.run(flags+['-Dpal3_renderer_effect_quad=pal3_renderer_effect_quad_reference',
                '-Dpal3_performance_draw=pal3_performance_draw_reference','-c',str(reference),'-o',str(obj)],capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            built=subprocess.run(flags+[str(ROOT/'tests/effect_exact_div_test.c'),str(obj),
                '-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            checked=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(checked.returncode,0,checked.stdout+checked.stderr)
            self.assertIn('192 full quad/color/depth comparisons',checked.stdout)
            print(checked.stdout.strip())

if __name__=='__main__':unittest.main()
