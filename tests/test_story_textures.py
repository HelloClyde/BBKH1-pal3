"""Scripted facial skins are independent of ordinary animation clip coverage."""
from pathlib import Path
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT/'tools'), str(ROOT/'tools/legacy_assets')]
from build_story_textures import Resources, audit, texture_references
from build_assets import ADDITIONAL_ACTOR_TEXTURES
from pal3_pack import build_pack, SectionPayload, SectionType as S


class StoryTextureTests(unittest.TestCase):
    def test_q05_fatal_instruction_keeps_its_source_location(self):
        constants = b'109_B\0'
        code = struct.pack('<4HI6I', 116, 0, 2, 8, 1540, 5, 0, 0, 0, 0, 0)
        raw = build_pack(b'P3C\0', [
            SectionPayload(S.SCRIPT_CODE, code, 1, 36),
            SectionPayload(S.SCRIPT_PROCEDURES, struct.pack('<8I',1002,0,1,0,0,0,0,0),1,32),
            SectionPayload(S.SCRIPT_CONSTANTS, constants, len(constants), 1)], bytes(32))
        self.assertEqual(texture_references(raw, 'script/Q05.p3c'), [dict(
            script='script/Q05.p3c', procedure=1002, pc=1540, role=5,
            texture='109_B', actor=109, action='109B')])

    def test_all_owned_script_texture_operands_have_extraction_recipes(self):
        base = ROOT/'build/trade-presentation/PAL3'
        if not (base/'manifest.p3m').is_file():
            self.skipTest('Optional owner-supplied converted scripts are absent')
        report = audit((base/'manifest.p3m').read_bytes(), Resources(base))
        recipes = {(int(role), action.upper()) for role, _, _, action in ADDITIONAL_ACTOR_TEXTURES}
        self.assertGreater(report['scripts'], 0)
        self.assertTrue(report['references'])
        for ref in report['references']:
            self.assertIn((ref['actor'], ref['action']), recipes, ref)


if __name__ == '__main__':
    unittest.main()
