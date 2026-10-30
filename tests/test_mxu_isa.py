from pathlib import Path
import struct,sys,unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from validate_mxu_isa import START,END,classify,validate

class JZ4740InstructionTests(unittest.TestCase):
    def test_known_release2_words_from_failed_candidate_are_rejected(self):
        words=[0x701a5567,0x701ed667,0x7005e646,0x70883059]
        report=validate(START+struct.pack('<4I',*words)+END)
        self.assertFalse(report['ok']);self.assertEqual(len(report['rejected']),4)
        self.assertEqual([x['name'] for x in report['rejected']],['S32OR','S32XOR','D16SLT','D32ASUM'])
    def test_release1_counterpart_and_existing_kernels_are_allowed(self):
        for word in [0x70083059,0x7300497d,0x73e99676,0x7008042f,0x70a001d0]:
            self.assertTrue(classify(word)[1],hex(word))
    def test_unknown_extensions_and_unterminated_code_are_rejected(self):
        self.assertFalse(classify(0x7000003f)[1])
        with self.assertRaises(ValueError):validate(START+b'\0'*4)
    def test_unreviewed_release1_is_not_misidentified_as_release2(self):
        name,allowed,reason=classify(0x70000027)
        self.assertEqual(name,'D32SARW');self.assertFalse(allowed)
        self.assertIn('Release-1',reason)
    def test_ordinary_mips_and_absent_mxu_are_accepted(self):
        self.assertTrue(validate(b'\0'*16)['ok'])
        self.assertTrue(validate(START+struct.pack('<2I',0x00434025,0x27bdffb0)+END)['ok'])

if __name__=='__main__':unittest.main()
