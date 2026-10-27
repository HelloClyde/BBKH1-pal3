"""Check real indexed-map ownership, invalidation and allocator failures."""
from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class MapCacheTests(unittest.TestCase):
    def test_cache_ownership_and_failure_lifetimes(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-map-cache-') as folder:
            for replay in (0,1):
                with self.subTest(replay=replay):
                    exe=Path(folder)/f'test-{replay}.exe'
                    result=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections','-fdata-sections',
                        '-DH1PAL3_NATIVE=1',f'-DPAL3_MAP_REPLAY={replay}','-Wall','-Wextra','-Werror',
                        '-Wno-attributes','-Wno-pointer-to-int-cast',
                        '-I',str(ROOT/'include'),'-I',str(ROOT/'platform'),
                        str(ROOT/'src/memory.c'),str(ROOT/'tests/map_cache_test.c'),
                        '-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
                    self.assertEqual(result.returncode,0,result.stdout+result.stderr)
                    result=subprocess.run([str(exe)],capture_output=True,text=True)
                    self.assertEqual(result.returncode,0,result.stdout+result.stderr)
                    self.assertIn('ownership, invalidation, failures and peak lifetime passed',result.stdout)
if __name__=='__main__':unittest.main()
