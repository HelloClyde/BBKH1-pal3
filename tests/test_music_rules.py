from pathlib import Path
import shutil,subprocess,sys,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_music_addon import parse_music_rules

class MusicRulesTests(unittest.TestCase):
    def test_owner_table_parser_and_invalid_input(self):
        raw=b'BEGIN,scene\nq00 $PI50& // comment\nq00_room $NONE&\nEND\nBEGIN,combat\nq00 $PI51&\nEND\n'
        self.assertEqual(parse_music_rules(raw),[('q00','pi50',0),('q00_room','none',0),('q00','pi51',1)])
        for invalid in (b'',b'outside $PI50&',b'BEGIN,scene\nq00 $PI50&\nq00 $PI51&\nEND',b'BEGIN,scene\nq00 $bad&\nEND'):
            with self.subTest(invalid=invalid),self.assertRaises(ValueError):parse_music_rules(invalid)
    def test_actual_runtime_lookup(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-music-') as d:
            exe=Path(d)/'test.exe'
            built=subprocess.run([cc,'-std=gnu11','-O2','-Wall','-Wextra','-Werror','-Wno-attributes',
                '-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),str(ROOT/'tests/music_rules_test.c'),'-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            result=subprocess.run([str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
