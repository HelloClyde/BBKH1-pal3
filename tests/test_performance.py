from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]

class PerformanceTests(unittest.TestCase):
    def test_stream_decode_and_original_rendering_in_c(self):
        compiler=shutil.which('gcc')
        if not compiler:self.skipTest('host GCC required')
        resources=ROOT/'build/resources/PAL3/combat'
        if not (resources/'perf501.p3b').exists():self.skipTest('original owned resources required')
        with tempfile.TemporaryDirectory(prefix='pal3-performance-') as tmp:
            exe=Path(tmp)/'test.exe'
            cmd=[compiler,'-std=gnu11','-O2','-DH1PAL3_NATIVE=1','-Wall','-Wextra','-Werror',
                 '-Wno-attributes','-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),
                 str(ROOT/'tests/performance_test.c'),'-o',str(exe)]
            result=subprocess.run(cmd,capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            result=subprocess.run([str(exe),str(resources)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertIn('performance checks=',result.stdout)
            print(result.stdout.strip())

if __name__=='__main__':unittest.main()
