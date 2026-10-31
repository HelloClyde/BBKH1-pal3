"""Keep stale retail scene IDs harmless without hiding lost authored NPCs."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SceneActorDispatchTests(unittest.TestCase):
    def test_retail_scene_actor_dispatch(self):
        compiler = shutil.which('gcc')
        if not compiler:
            self.skipTest('host GCC is required')
        with tempfile.TemporaryDirectory(prefix='pal3-dispatch-') as directory:
            executable = Path(directory) / 'dispatch.exe'
            build = subprocess.run([compiler, '-std=gnu11', '-O2', '-flto',
                '-ffunction-sections', '-fdata-sections', '-Wno-attributes',
                '-I', str(ROOT / 'platform'), '-I', str(ROOT / 'include'),
                str(ROOT / 'tests/sce_actor_dispatch_test.c'),
                '-Wl,--gc-sections', '-o', str(executable)], capture_output=True, text=True)
            self.assertEqual(build.returncode, 0, build.stdout + build.stderr)
            result = subprocess.run([str(executable)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('scene actor dispatch checks=', result.stdout)


if __name__ == '__main__':
    unittest.main()
