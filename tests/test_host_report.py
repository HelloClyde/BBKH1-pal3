from pathlib import Path
import sys,unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from run_host_tests import summarize_output

class HostReportTests(unittest.TestCase):
    def test_success_with_and_without_optional_skips(self):
        for tail,skipped in [('OK',0),('OK (skipped=3)',3)]:
            result=summarize_output('Ran 12 tests in 1.0s\n\n'+tail+'\n',0,True)
            self.assertTrue(result['ok'])
            self.assertEqual((result['tests'],result['skipped']),(12,skipped))

    def test_failure_missing_summary_and_changed_sources(self):
        success='Ran 12 tests in 1.0s\nOK\n'
        for log,code,unchanged in [(success,1,True),(success,0,False),
            ('Ran 12 tests in 1.0s\nFAILED (failures=1)\n',1,True),
            ('Ran 12 tests in 1.0s\n',0,True),('OK\n',0,True),
            ('Ran 2 tests in 1.0s\nOK (skipped=3)\n',0,True)]:
            self.assertFalse(summarize_output(log,code,unchanged)['ok'])
        self.assertTrue(summarize_output(success,1,True)['sources_unchanged'])

if __name__=='__main__':unittest.main()
