"""Compare installed actor UVs with the owner's original MV3 corner indices.

The compatibility catalogue contains hashes, never guessed model IDs. It lets
the BDA correct verified legacy packs without rewriting a large resource PAK.
"""
from pathlib import Path
import argparse,hashlib,json,struct,sys,time
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
import build_assets as b
from pal3_formats import Reader
from pal3_convert import quantize_uv_s32
from pal3_pack import parse_pack,build_pack,SectionPayload,SectionType as S
from pal3_storage import decode_storage_blob
from pack_asset_bundle import parse_asset_bundle,bundle_path_hash

def mv3_uv(data):
    r=Reader(data);assert r.read(4)==b'MV3\0'
    version,duration,materials,unknown,models,actions=r.unpack('6I');r.read(actions*20)
    for _ in range(unknown):r.read(68);r.read(r.u32()*68)
    textured=[]
    for _ in range(materials):
        r.read(68);names=[r.sized_string() for _ in range(4)];textured.append(bool(names[0]))
    result=[];base=0
    for _ in range(models):
        r.read(64);vertices=r.u32();r.read(24);frames=r.u32();r.read(frames*(4+vertices*8))
        uv=[r.unpack('2f') for _ in range(r.u32())]
        for _ in range(r.u32()):
            material=r.u32()
            for _ in range(r.u32()):
                vi=r.unpack('3H');ti=r.unpack('3H')
                if all(i<len(uv) for i in ti):coords=[uv[i] for i in ti]
                elif not textured[material]:coords=[(0.,0.)]*3
                else:raise ValueError('Invalid textured MV3 UV indices')
                u=quantize_uv_s32([c[0] for c in coords],256)
                v=quantize_uv_s32([-c[1] for c in coords],256)
                result.append([(base+vi[i],u[i],v[i],material) for i in range(3)])
            r.read(r.u32()*4)
        base+=vertices
    assert r.position==len(data)
    return result

def compare(pack,triangles):
    info=struct.unpack('<6I',pack.section(S.ACTOR_INFO).data);section=pack.section(S.ACTOR_TRIANGLES)
    if len(triangles)!=info[2]:return dict(status='topology_differs')
    period=info[3]*32;maximum=[0,0,0];total=[0,0,0];corners=0
    for i,tri in enumerate(triangles):
        material=struct.unpack_from('<H',section.data,i*32+30)[0]
        for j,(vi,u,v,mat) in enumerate(tri):
            actual=struct.unpack_from('<Hii',section.data,i*32+j*10)
            if vi!=actual[0] or material!=mat:return dict(status='topology_differs')
            expected=(u*info[3]//256,v*info[4]//256)
            errors=(actual[1]-expected[0],actual[2]-expected[1],actual[2]+expected[1])
            for k,e in enumerate(errors):
                e=abs((e+period//2)%period-period//2);maximum[k]=max(maximum[k],e);total[k]+=e
            corners+=1
    if maximum[0]>1:status='u_differs'
    elif maximum[1]<=1:status='correct'
    elif maximum[2]<=1:status='legacy_v_reversed'
    else:status='v_differs'
    return dict(status=status,maximum=maximum,mean=[v/corners for v in total],corners=corners,texture_size=info[3])

def canonical_mv3_pack(raw,source):
    """Restore corner UVs only; retain frame positions, indices and timing."""
    pack=parse_pack(raw);triangles=mv3_uv(source);section=pack.section(S.ACTOR_TRIANGLES)
    info=struct.unpack('<6I',pack.section(S.ACTOR_INFO).data)
    if len(triangles)!=section.count:raise ValueError('MV3 topology count changed')
    data=bytearray(section.data)
    for i,tri in enumerate(triangles):
        material=struct.unpack_from('<H',data,i*32+30)[0]
        for j,(vertex,u,v,mat) in enumerate(tri):
            if struct.unpack_from('<H',data,i*32+j*10)[0]!=vertex or material!=mat:
                raise ValueError('MV3 vertex/material order changed')
            struct.pack_into('<ii',data,i*32+j*10+2,u*info[3]//256,v*info[4]//256)
    sections=[SectionPayload(s.type,bytes(data) if s.type==S.ACTOR_TRIANGLES else bytes(s.data),s.count,s.stride,s.flags) for s in pack.sections]
    return build_pack(pack.magic,sections,pack.source_sha256,flags=pack.flags|1)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--install',type=Path,required=True)
    p.add_argument('--resources',type=Path,default=ROOT/'build/resources-movie480/PAL3')
    p.add_argument('--output',type=Path,default=ROOT/'build/texture-aa-research/actor-uv-audit.json')
    p.add_argument('--write-compat',action='store_true')
    args=p.parse_args();start=time.monotonic()
    archive=b.CpkArchive(args.install/'basedata/basedata.cpk',b.LzoDecoder(b.locate_lzo(None)))
    bundle=(args.resources/'PAL3.PAK').read_bytes();index={k:(o,n) for k,o,n in parse_asset_bundle(bundle)}
    manifest=(args.resources/'manifest.p3m').read_bytes();rows=[];cache={};wrong={}
    for ident,action,path,flags,vertices in sorted(b.decode_manifest_actor_entries(manifest)):
        stem=Path(path).stem;role=stem.split('_',1)[0].lower();source=f'role/{role}/{action.lower()}.mv3'
        if '_TEX_' in stem:
            spec=next(s for s in b.ADDITIONAL_ACTOR_TEXTURES if s[0].lower()==role and s[3].upper()==action.upper())
            source=f'role/{role}/{spec[1].lower()}.mv3'
        o,n=index[bundle_path_hash(path)];pack=parse_pack(decode_storage_blob(bundle[o:o+n]))
        if source not in archive.entries:
            rows.append(dict(path=path,status='not_mv3',source_hash=pack.source_sha256.hex()));continue
        if source not in cache:
            raw=archive.read(source);cache[source]=(mv3_uv(raw),hashlib.sha256(raw).hexdigest())
        tris,digest=cache[source];row=compare(pack,tris)
        row.update(path=path,source=source,source_sha256=digest,source_hash=pack.source_sha256.hex(),pack_flags=pack.flags)
        if row['status']=='legacy_v_reversed':wrong[pack.source_sha256.hex()]=path
        rows.append(row)
        if len(rows)%100==0:print(json.dumps(dict(checked=len(rows),seconds=round(time.monotonic()-start,1))),flush=True)
    # Live menu meshes were derived from these same old actor packs. Check
    # their UVs against the exact selected source before adding their hashes.
    by_path={r['path']:r for r in rows};choices={}
    for ident,action,path,*_ in b.decode_manifest_actor_entries(manifest):choices.setdefault(ident,[]).append((action,path))
    from pal3_gdb import read_combat_database
    database=read_combat_database(archive.read('cbdata/pal3_softstar.gdb'))
    previews=[]
    for actor in sorted(database.actors.values(),key=lambda a:a.actor_id):
        try:ident=actor.actor_id if actor.actor_type==0 else b.actor_runtime_id(actor.model_id)
        except ValueError:continue
        options=sorted(choices.get(ident,[]),key=lambda p:(p[0] not in ('J01','Z1','Z01'),p[0]))
        path=f'ui/models/m_{actor.actor_id}.p3i';key=bundle_path_hash(path)
        if not options or key not in index:continue
        source_path=options[0][1];source_row=by_path[source_path]
        if source_row['status']!='legacy_v_reversed':continue
        o,n=index[key];preview=parse_pack(decode_storage_blob(bundle[o:o+n]))
        tris,_=cache[source_row['source']];row=compare(preview,tris)
        row.update(path=path,source=source_path,source_hash=preview.source_sha256.hex())
        if row['status']=='legacy_v_reversed':wrong[preview.source_sha256.hex()]=path
        previews.append(row)
    counts={name:sum(r['status']==name for r in rows) for name in sorted({r['status'] for r in rows})}
    result=dict(ok=not any(counts.get(n,0) for n in ('topology_differs','u_differs','v_differs')),counts=counts,
        bundle_sha256=hashlib.sha256(bundle).hexdigest(),manifest_sha256=hashlib.sha256(manifest).hexdigest(),records=rows,previews=previews)
    result['ok']=result['ok'] and not any(r['status'] not in ('correct','legacy_v_reversed') for r in previews)
    assert not any(r['status']=='correct' and r['source_hash'] in wrong for r in rows)
    args.output.parent.mkdir(parents=True,exist_ok=True);args.output.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    if args.write_compat:
        if not result['ok']:raise RuntimeError('Resolve every UV discrepancy before generating compatibility data')
        metadata=ROOT/'reference/actor_uv_compat.json'
        metadata.write_text(json.dumps(dict(version=1,bundle_sha256=result['bundle_sha256'],wrong=wrong),indent=2)+'\n',encoding='utf-8')
        lines=['/* Generated by tools/audit_actor_uv.py from verified legacy MV3 packs. */',f'#define PAL3_LEGACY_UV_HASH_COUNT {len(wrong)}u',f'static const u8 pal3_legacy_uv_hashes[{len(wrong)}][32] = {{']
        for digest,path in sorted(wrong.items()):lines.append('    {'+','.join('0x'+digest[i:i+2] for i in range(0,64,2))+'}, /* '+path+' */')
        lines.append('};');(ROOT/'include/pal3_actor_uv_compat.inc').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    print(json.dumps(dict(ok=result['ok'],counts=counts,hashes=len(wrong),seconds=round(time.monotonic()-start,1))),flush=True)

if __name__=='__main__':main()
