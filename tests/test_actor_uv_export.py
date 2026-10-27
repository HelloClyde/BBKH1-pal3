"""Prevent texture upgrades from retaining the old reversed MV3 V origin."""
from pathlib import Path
import json,struct,sys,unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from audit_actor_uv import canonical_mv3_pack
from actor_uv import canonicalize,needs_flip
from pack_role import encode_actor_pack
from pal3_pack import parse_pack,build_pack,SectionPayload,SectionType as S

def source(indices=(0,1,2)):
    out=bytearray(b'MV3\0'+struct.pack('<6I',1,160,1,0,1,0))
    out+=struct.pack('<17f',*([1.]*17))
    for name in (b's.tga\0',b'',b'',b''):out+=struct.pack('<I',len(name))+name
    out+=bytes(64)+struct.pack('<I',3)+bytes(24)+struct.pack('<II',1,0)
    out+=struct.pack('<3h2B',0,0,0,0,0)*3
    out+=struct.pack('<I6f',3,.125,.25,.875,.25,.125,.75)
    out+=struct.pack('<III3H3HI',1,0,1,*indices,0,1,2,0)
    return bytes(out)

def legacy():
    digest=bytes.fromhex(next(iter(json.loads((ROOT/'reference/actor_uv_compat.json').read_text(encoding='utf-8'))['wrong'])))
    raw=encode_actor_pack([[(0,0,0),(10,0,0),(0,10,0)]],
        [[(0,1024,2048),(1,7168,2048),(2,1024,6144)]],[0x39e7]*65536,digest,999)
    pack=parse_pack(raw)
    return build_pack(pack.magic,[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in pack.sections],digest,flags=0)

class ActorUvExportTests(unittest.TestCase):
    def test_upgrade_restores_original_corners_and_retains_motion(self):
        old=parse_pack(legacy());raw=canonical_mv3_pack(legacy(),source());new=parse_pack(raw)
        self.assertEqual(struct.unpack('<HiiHiiHiiH',new.section(S.ACTOR_TRIANGLES).data),
            (0,1024,-2048,1,7168,-2048,2,1024,-6144,0))
        self.assertEqual(new.flags&1,1)
        for s in old.sections:
            if s.type!=S.ACTOR_TRIANGLES:self.assertEqual(bytes(s.data),bytes(new.section(s.type).data))
        self.assertEqual(canonical_mv3_pack(raw,source()),raw)
    def test_known_pack_repair_is_idempotent(self):
        old=legacy();self.assertTrue(needs_flip(parse_pack(old)))
        fixed=canonicalize(old);self.assertFalse(needs_flip(parse_pack(fixed)))
        self.assertEqual(canonicalize(fixed),fixed)
        self.assertEqual(fixed,canonical_mv3_pack(old,source()))
    def test_source_topology_change_is_rejected(self):
        with self.assertRaisesRegex(ValueError,'vertex/material'):canonical_mv3_pack(legacy(),source((2,1,0)))
if __name__=='__main__':unittest.main()
