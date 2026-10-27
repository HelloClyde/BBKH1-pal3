from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class H264ColorTests(unittest.TestCase):
    def test_rgb565_lookup_matches_all_yuv_colors(self):
        gcc=shutil.which('gcc')
        if not gcc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-avc-color-') as out:
            executable=Path(out)/'color.exe'
            command=[gcc,'-O2','-flto','-std=gnu11','-ffunction-sections','-fdata-sections','-Wno-attributes',
                     '-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),str(ROOT/'tests/h264_color_test.c'),
                     '-Wl,--gc-sections','-o',str(executable)]
            built=subprocess.run(command,capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            tested=subprocess.run([str(executable)],capture_output=True,text=True)
            self.assertEqual(tested.returncode,0,tested.stdout+tested.stderr)
            self.assertIn('16777216',tested.stdout)
