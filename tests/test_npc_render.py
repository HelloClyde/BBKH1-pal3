"""Compile and exercise production NPC idle/hold animation and default lookup."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
ROOT=Path(__file__).resolve().parents[1]

class NpcRenderTests(unittest.TestCase):
    def test_animation_and_special_default_actions(self):
        compiler=shutil.which('gcc')
        if not compiler:self.skipTest('host GCC is required')
        with tempfile.TemporaryDirectory(prefix='pal3-npc-render-') as directory:
            executable=Path(directory)/'probe.exe'
            command=[compiler,'-std=gnu11','-O2','-flto','-ffunction-sections',
                '-fdata-sections','-Wno-attributes','-Wall','-Wextra','-Werror',
                '-Wno-pointer-to-int-cast','-Wno-unused-function','-DH1PAL3_NATIVE=1',
                '-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),
                str(ROOT/'src/asset.c'),str(ROOT/'tests/npc_render_test.c'),
                '-Wl,--gc-sections','-o',str(executable)]
            built=subprocess.run(command,text=True,capture_output=True)
            self.assertEqual(built.returncode,0,built.stdout+built.stderr)
            run=subprocess.run([str(executable)],text=True,capture_output=True)
            self.assertEqual(run.returncode,0,run.stdout+run.stderr)
            self.assertIn('NPC render checks=12',run.stdout)

if __name__=='__main__':unittest.main()
