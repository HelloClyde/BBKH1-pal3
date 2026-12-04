from pathlib import Path
import shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
class CombatMovieTests(unittest.TestCase):
    def test_blocking_lifecycle_repeated_items_and_errors(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory()as tmp:
            exe=Path(tmp)/'test.exe'
            p=subprocess.run([cc,'-std=gnu11','-O2','-DH1PAL3_NATIVE=1','-Wall','-Wextra','-Werror','-Wno-attributes',
                '-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),str(ROOT/'tests/combat_movie_test.c'),
                str(ROOT/'src/combat_movie.c'),'-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(p.returncode,0,p.stdout+p.stderr)
            p=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(p.returncode,0,p.stdout+p.stderr);print(p.stdout.strip())
if __name__=='__main__':unittest.main()
