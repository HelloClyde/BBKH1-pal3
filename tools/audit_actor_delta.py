"""Offline actor-frame delta projection. Not readable by the current BDA."""
import argparse,collections,json,mmap,struct,sys,time
from pathlib import Path
import lz4.block
ROOT=Path(__file__).resolve().parents[1];sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from audit_remaining_storage import decode
from audit_shuffle_storage import delta_frames
from pack_asset_bundle import BUNDLE_HEADER,BUNDLE_RECORD,bundle_path_hash
from pal3_pack import parse_pack,SectionType as S

def inspect(path,names,hc_rows):
    byname={r['path']:r['after'] for r in hc_rows};rows=[];totals=collections.Counter()
    with path.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as mm:
        _,_,n,index,_,_=BUNDLE_HEADER.unpack_from(mm)
        for i in range(n):
            key,at,size=BUNDLE_RECORD.unpack_from(mm,index+i*12);name=names.get(key,f'lod/{key:08x}')
            if names and not name.startswith('role/'):continue
            raw=decode(mm[at:at+size]);pack=parse_pack(raw);frames=pack.section(S.ACTOR_FRAMES)
            nf,nv,*_=struct.unpack('<6I',pack.section(S.ACTOR_INFO).data);assert frames.size==nf*nv*6 and nf and nv
            transformed=delta_frames(raw,frames.offset,frames.size,nv*3)
            encoded=lz4.block.compress(transformed,mode='high_compression',compression=12,store_size=False)
            rebuilt=delta_frames(lz4.block.decompress(encoded,uncompressed_size=len(raw)),frames.offset,frames.size,nv*3,True)
            assert rebuilt==raw,name
            hc=byname.get(name,size);delta=20+len(encoded);best=min(size,hc,delta)
            # Conservative option: only enable the new codec for clear gains.
            use_delta=delta<hc and hc-delta>=4096 and delta<=hc*.90
            conservative=delta if use_delta else min(size,hc)
            totals.update(before=size,hc_only=min(size,hc),best=best,conservative=conservative,members=1,
                          delta_better=delta<hc,conservative_delta_members=use_delta,restored_frame_bytes=frames.size if use_delta else 0)
            rows.append(dict(path=name,before=size,hc=hc,delta=delta,best=best,conservative=conservative,frames=nf,vertices=nv,frame_bytes=frames.size))
            if len(rows)%500==0:print(json.dumps(dict(bundle=path.name,actors=len(rows))),flush=True)
    return dict(totals=dict(totals),rows=rows)

def main():
    p=argparse.ArgumentParser();p.add_argument('--pak',type=Path,required=True);p.add_argument('--list',type=Path,required=True)
    p.add_argument('--lod',type=Path,required=True);p.add_argument('--hc-report',type=Path,required=True)
    p.add_argument('--output',type=Path,default=ROOT/'build/actor-delta-projection.json');a=p.parse_args();start=time.monotonic()
    names={bundle_path_hash(l.split('\t')[0]):l.split('\t')[0] for l in a.list.read_text(encoding='utf-8').splitlines()}
    hc=json.loads(a.hc_report.read_text(encoding='utf-8'))
    main=inspect(a.pak,names,hc['main']['improved']);lod=inspect(a.lod,{},hc['lod']['improved'])
    non_actor=sum(s['before']-s['after'] for name,s in hc['main']['groups'].items() if name!='role')
    before=751199102;best=before-non_actor;conservative=best
    for result in (main,lod):
        t=result['totals'];best-=t['before']-t['best'];conservative-=t['before']-t['conservative']
    report=dict(main=main,lod=lod,baseline_device_bytes=before,projected_best_bytes=best,
        projected_conservative_bytes=conservative,all_decoded_bytes_identical=True,requires_new_loader=True,
        current_bda_compatible=False,physical_performance_verified=False,installed_files_modified=False,
        projection_excludes_bundle_alignment_and_final_format_adjustments=True,seconds=round(time.monotonic()-start,2))
    a.output.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({**{k:v for k,v in report.items() if k not in ('main','lod')},'main':main['totals'],'lod':lod['totals']}),flush=True)

if __name__=='__main__':main()
