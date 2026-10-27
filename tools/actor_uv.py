"""Canonicalize only UV layouts verified against original MV3 source data."""
from pathlib import Path
import json,struct,sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pal3_pack import parse_pack,build_pack,SectionPayload,SectionType as S
_known=None

def needs_flip(pack):
    global _known
    if pack.flags&1:return False
    if _known is None:_known=set(json.loads((ROOT/'reference/actor_uv_compat.json').read_text(encoding='utf-8'))['wrong'])
    return pack.source_sha256.hex() in _known

def canonicalize(raw):
    pack=parse_pack(raw)
    if not needs_flip(pack):return raw
    triangles=pack.section(S.ACTOR_TRIANGLES);data=bytearray(triangles.data)
    for i in range(triangles.count):
        for corner in range(3):
            offset=i*triangles.stride+corner*10+6
            struct.pack_into('<i',data,offset,-struct.unpack_from('<i',data,offset)[0])
    sections=[SectionPayload(s.type,bytes(data) if s.type==S.ACTOR_TRIANGLES else bytes(s.data),s.count,s.stride,s.flags) for s in pack.sections]
    return build_pack(pack.magic,sections,pack.source_sha256,flags=pack.flags|1)
