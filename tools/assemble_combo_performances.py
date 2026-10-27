#!/usr/bin/env python3
"""Merge verified combo sections into the latest combat pack/manifest.

Auxiliary perf501..510.p3b stay unwrapped so the runtime can seek individual
LZ4 frames. This deliberately does not rebuild PAL3.PAK or modify other entries.
"""
import argparse,hashlib,json,struct,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent/'legacy_assets'))
from pal3_pack import parse_pack,build_pack,SectionPayload,MAGIC_COMBAT
from pal3_storage import decode_storage_blob,encode_storage_blob
from build_assets import replace_manifest_entry_metadata,ENTRY_COMBAT,write_atomic


def validate_timelines(sections, results, research):
    expected={r['combo']:r['frames'] for r in results}
    clocks=json.loads((research/'combo-original-clocks.json').read_text(encoding='utf8'))
    if any(len(clocks[str(combo)])!=count for combo,count in expected.items()):
        raise ValueError('visual and original manager clock lengths differ')
    camera=sections[0x70019].data
    if len(camera)<20:raise ValueError('camera section truncated')
    magic,version,records,frames,fps=struct.unpack_from('<4s4I',camera)
    if (magic,version,records,frames,fps)!=(b'P3CM',1,60,sum(expected.values())*6,30):
        raise ValueError('camera timeline header differs from final performance index')
    if len(camera)!=20+records*16+frames*32:raise ValueError('camera section length mismatch')
    first=0
    for index,(combo,variant) in enumerate((c,v)for c in expected for v in range(6)):
        if struct.unpack_from('<4I',camera,20+index*16)!=(combo,variant,first,expected[combo]):
            raise ValueError(f'camera timeline not final: {combo}/{variant}')
        first+=expected[combo]
    actors=sections[0x7001a].data
    if len(actors)!=sum(expected.values())*30*32:
        raise ValueError('actor timeline length differs from final performance index')
    offset=0
    for combo,count in expected.items():
        for tick in range(count):
            for actor in (101,104,106,107,102):
                for formation in range(1,7):
                    if (struct.unpack_from('<3H',actors,offset)!=(combo,tick,actor) or
                            actors[offset+25]!=formation):
                        raise ValueError(f'actor timeline not final: {combo}/{tick}/{actor}/{formation}')
                    offset+=32
    for offset in range(0,len(sections[0x7001e].data),16):
        combo,tick,actor,hand,reserved,new,old,alpha_new,alpha_old,tail=struct.unpack_from(
            '<HHHBBHHBBH',sections[0x7001e].data,offset)
        if (combo not in expected or tick>=expected[combo] or actor not in (101,104,106,107,102)
                or hand>1 or reserved or tail or not 0<=old<=new<=tick):
            raise ValueError('blade history outside final timeline')


def assemble(resources,research,reports):
    path=resources/'combat/PAL3.p3b'
    original=parse_pack(decode_storage_blob(path.read_bytes()),MAGIC_COMBAT)
    sections={s.type:SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags)for s in original.sections}
    index=bytearray();results=[]
    for combo in range(501,511):
        perf=resources/'combat'/f'perf{combo}.p3b'
        blob=perf.read_bytes();pack=parse_pack(blob,MAGIC_COMBAT)
        info=struct.unpack('<8I',pack.section(0x70012).data)
        report=json.loads((reports/f'combo-{combo}.json').read_text(encoding='utf8'))
        if info[0]!=combo or info[5]!=64 or not info[7] or report['frame_count']!=info[2] or report['sha256']!=hashlib.sha256(blob).hexdigest():
            raise ValueError(f'outdated combo {combo} metadata')
        index.extend(struct.pack('<4I',combo,info[2],info[3],len(blob)))
        results.append({'combo':combo,'frames':info[2],'peak_quads':info[3],'bytes':len(blob),'sha256':report['sha256']})
    sections[0x70011]=SectionPayload(0x70011,bytes(index),10,16)
    additions=((0x70019,'combo-camera-section.bin',1),(0x7001a,'combo-actor-section.bin',32),
               (0x7001b,'combo-bone-section.bin',56),(0x7001c,'combo-weapon-section.bin',8),
               (0x7001d,'combo-blade-point-section.bin',20),(0x7001e,'combo-blade-history-section.bin',16),
               (0x7001f,'combo-frame-time-section.bin',8))
    for type_,name,stride in additions:
        data=(research/name).read_bytes()
        if not data or len(data)%stride:raise ValueError(f'invalid {name}')
        sections[type_]=SectionPayload(type_,data,len(data)//stride,stride)
    validate_timelines(sections,results,research)
    sections=sorted(sections.values(),key=lambda s:s.type)
    digest=hashlib.sha256(b''.join(struct.pack('<I',s.type)+s.data for s in sections)).digest()
    combined=build_pack(MAGIC_COMBAT,sections,digest)
    if len(combined)>8*1024*1024:raise ValueError('main combat pack exceeds bounded loader')
    # Preserve concurrent scene/actor/audio manifest additions.
    manifest=replace_manifest_entry_metadata((resources/'manifest.p3m').read_bytes(),
        'combat/PAL3.p3b',combined,expected_kind=ENTRY_COMBAT)
    write_atomic(path,encode_storage_blob(combined))
    write_atomic(resources/'manifest.p3m',manifest)
    report={'combat_raw_bytes':len(combined),'combat_stored_bytes':path.stat().st_size,
            'combat_raw_sha256':hashlib.sha256(combined).hexdigest(),
            'performance_total_bytes':sum(r['bytes']for r in results),'performances':results,
            'sections':[{'type':hex(s.type),'size':len(s.data),'stride':s.stride}for s in sections]}
    (reports/'assembly.json').write_text(json.dumps(report,indent=2),encoding='utf8')
    print(json.dumps(report,indent=2))

if __name__=='__main__':
    root=Path(__file__).resolve().parents[1]
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resources',type=Path,default=root/'build/resources/PAL3')
    p.add_argument('--research',type=Path,default=root/'build/reports/original-effect-research')
    p.add_argument('--reports',type=Path,default=root/'build/reports/original-performances')
    args=p.parse_args();assemble(args.resources,args.research,args.reports)
