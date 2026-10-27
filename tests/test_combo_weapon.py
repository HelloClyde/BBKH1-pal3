"""Real C weapon transforms and trails, driven by the licensed baked assets."""
from pathlib import Path
import json
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/legacy_assets'))
from pal3_pack import parse_pack
from pal3_storage import decode_storage_blob


class ComboWeaponTests(unittest.TestCase):
    def test_equipped_geometry_and_original_history_in_actual_c(self):
        compiler = shutil.which('gcc')
        if not compiler:
            self.skipTest('host GCC is required')
        research = ROOT / 'build/reports/original-effect-research'
        names = ['actor', 'bone', 'weapon', 'blade-point', 'blade-history', 'frame-time']
        paths = [research / f'combo-{name}-section.bin' for name in names]
        if not all(path.exists() for path in paths):
            self.skipTest('licensed original Action/weapon/BladeMgr baking required')
        clips = json.loads((ROOT / 'build/reports/combo-actor-clips.json').read_text(encoding='utf8'))['clips']
        weapons = json.loads((research / 'combo-weapons.json').read_text(encoding='utf8'))['weapons']
        with tempfile.TemporaryDirectory(prefix='pal3-combo-weapon-') as directory:
            directory = Path(directory)
            fixture = bytearray()
            for path in paths:
                blob = path.read_bytes()
                fixture += struct.pack('<I', len(blob)) + blob
            fixture += struct.pack('<I', len(clips))
            for clip in clips:
                path=ROOT/'build/resources/PAL3'/clip['path']
                pack=parse_pack(decode_storage_blob(path.read_bytes()),b'P3A\0')
                fixture += struct.pack('<3I', clip['actor_id'], int(clip['action'][1:]), clip['duration_ticks'])
                fixture += pack.section(0x30001).data
                fixture += pack.section(0x30002).data
            fixture += struct.pack('<I', len(weapons))
            for weapon in weapons:
                path = ROOT / f"build/resources/PAL3/role/{weapon['actor_id']}_W.p3a"
                pack = parse_pack(decode_storage_blob(path.read_bytes()), b'P3A\0')
                info = pack.section(0x30001).data
                frames = pack.section(0x30002).data
                fixture += struct.pack('<I', weapon['actor_id']) + info + frames
            source = directory / 'fixture.bin'
            source.write_bytes(fixture)
            exe = directory / 'test.exe'
            result = subprocess.run([compiler, '-std=gnu11', '-O2', '-DH1PAL3_NATIVE=1',
                '-Wall', '-Wextra', '-Werror', '-Wno-attributes', '-I', str(ROOT/'platform'),
                '-I', str(ROOT/'include'), str(ROOT/'tests/combo_weapon_test.c'), '-o', str(exe)],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
            result = subprocess.run([str(exe), str(source)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
            print(result.stdout.strip())


if __name__ == '__main__':
    unittest.main()
