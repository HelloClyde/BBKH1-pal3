"""Exercise actual C Action sample lookup against every baked original pose."""
from pathlib import Path
import json
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ComboActorTests(unittest.TestCase):
    def test_original_action_samples_in_actual_c(self):
        compiler = shutil.which('gcc')
        if not compiler:
            self.skipTest('host GCC is required')
        report = ROOT / 'build/reports/combo-actor-clips.json'
        samples = ROOT / 'build/reports/original-effect-research/combo-actor-section.bin'
        if not report.exists() or not samples.exists():
            self.skipTest('licensed original actor conversion and baking required')
        clips = json.loads(report.read_text(encoding='utf-8'))['clips']
        with tempfile.TemporaryDirectory(prefix='pal3-combo-actor-') as directory:
            directory = Path(directory)
            metadata = directory / 'metadata.txt'
            metadata.write_text('\n'.join(f"{c['actor_id']} {int(c['action'][1:])} {c['frames']} {c['duration_ticks']}" for c in clips),encoding='ascii')
            exe = directory/'test.exe'
            result = subprocess.run([compiler,'-std=gnu11','-O2','-DH1PAL3_NATIVE=1',
                '-Wall','-Wextra','-Werror','-Wno-attributes',
                '-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),
                str(ROOT/'tests/combo_actor_test.c'),'-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            result = subprocess.run([str(exe),str(samples),str(metadata)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertIn('combo actor checks=',result.stdout)
            print(result.stdout.strip())


if __name__ == '__main__':
    unittest.main()
