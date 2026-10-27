"""Measure further installed-size candidates without changing runtime files."""
import argparse,collections,hashlib,json,mmap,struct,sys,time,zlib
from pathlib import Path
import lz4.block
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pack_asset_bundle import BUNDLE_HEADER,BUNDLE_RECORD,bundle_path_hash
from pal3_pack import parse_pack
from pal3_storage import decode_storage_blob,STORAGE_HEADER

def sha(data):return hashlib.sha256(data).hexdigest()
def decode(blob,expected=None):
    if expected is None:
        if blob[:4]!=b'P3Z1':return blob
        _,version,expected,size=STORAGE_HEADER.unpack_from(blob);assert version==1 and size==len(blob)-16
        payload=blob[16:]
    else:payload=blob
    try:return lz4.block.decompress(payload,uncompressed_size=expected)
    except lz4.block.LZ4BlockError:
        wrapper=STORAGE_HEADER.pack(b'P3Z1',1,expected,len(payload))+payload
        return decode_storage_blob(wrapper)

def combat(blob,name):
    p=parse_pack(blob);by={s.type:s for s in p.sections}
    if not all(k in by for k in range(0x70012,0x70019)):return None
    frame=by[0x70013];geometry=by[0x70014].data;table=by[0x70015];pixels=by[0x70016].data;alpha=by[0x70017].data
    newbytes=0;verified=0;exact_saved=0;adjacent_saved=0;seen=set();previous=None
    for at,size,count,crc in struct.iter_unpack('<4I',frame.data):
        if not count:assert size==crc==0;continue
        old=bytes(geometry[at:at+size]);raw=decode(old,count*64);assert zlib.crc32(raw)&0xffffffff==crc
        packed=lz4.block.compress(raw,mode='high_compression',compression=12,store_size=False)
        if len(packed)>=size:packed=old
        assert decode(packed,count*64)==raw
        newbytes+=len(packed);verified+=1
        key=(count,crc,len(old),sha(old))
        if key in seen:exact_saved+=size
        if key==previous:adjacent_saved+=size
        seen.add(key);previous=key
    textures=[]
    for width,height,first_pixel,first_alpha,flags,reserved in struct.iter_unpack('<6I',table.data):
        n=width*height;assert not flags and not reserved
        data=bytes(pixels[first_pixel*2:(first_pixel+n)*2])+bytes(alpha[first_alpha:first_alpha+n])
        assert len(data)==n*3
        textures.append((width,height,len(data),sha(data)))
    within=collections.Counter(textures);texture_saved=sum((n-1)*key[2] for key,n in within.items())
    return dict(path=name,frames=frame.count,nonempty_frames_verified=verified,geometry_before=len(geometry),
        geometry_after_hc=newbytes,geometry_saved=len(geometry)-newbytes,
        identical_frame_alias_upper_bytes=exact_saved,adjacent_frame_alias_upper_bytes=adjacent_saved,
        repeated_texture_bytes=texture_saved,texture_keys=textures)

def inspect(path,names,with_combat):
    sizes=collections.defaultdict(lambda:dict(before=0,after=0,members=0,improved=0));rows=[];performances=[]
    with path.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as mm:
        _,_,n,index,_,total=BUNDLE_HEADER.unpack_from(mm);assert total==len(mm)
        for i in range(n):
            key,at,size=BUNDLE_RECORD.unpack_from(mm,index+i*12);name=names.get(key,f'lod/{key:08x}')
            if name.startswith('scene/'):continue
            old=mm[at:at+size]
            if with_combat and name.startswith('combat/perf'):
                result=combat(old,name)
                if result:performances.append(result);continue
            raw=decode(old);group=name.split('/')[0]
            block=lz4.block.compress(raw,mode='high_compression',compression=12,store_size=False)
            new=STORAGE_HEADER.pack(b'P3Z1',1,len(raw),len(block))+block
            after=min(size,len(new));assert decode(new)==raw
            stat=sizes[group];stat['before']+=size;stat['after']+=after;stat['members']+=1;stat['improved']+=after<size
            if after<size:rows.append(dict(path=name,before=size,after=after,decoded_sha256=sha(raw)))
            if (i+1)%500==0:print(json.dumps(dict(bundle=path.name,scanned=i+1,total=n)),flush=True)
    return dict(groups=dict(sizes),improved=rows,performances=performances)

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--pak',type=Path,required=True);p.add_argument('--list',type=Path,required=True)
    p.add_argument('--lod',type=Path,required=True);p.add_argument('--output',type=Path,default=ROOT/'build/remaining-storage-audit.json');a=p.parse_args()
    names={bundle_path_hash(l.split('\t')[0]):l.split('\t')[0] for l in a.list.read_text(encoding='utf-8').splitlines()}
    start=time.monotonic();main_result=inspect(a.pak,names,True);lod=inspect(a.lod,{},False)
    performances=main_result.pop('performances');global_tex=collections.Counter(t for x in performances for t in x['texture_keys'])
    tex_upper=sum((n-1)*key[2] for key,n in global_tex.items())
    for x in performances:del x['texture_keys']
    result=dict(main=main_result,lod=lod,combat=performances,combat_global_repeated_texture_bytes=tex_upper,
        total_whole_pack_saved=sum(s['before']-s['after'] for r in (main_result,lod) for s in r['groups'].values()),
        total_streamed_geometry_saved=sum(x['geometry_saved'] for x in performances),
        unchanged_decoded_payloads=True,performance_verified=False,source_files_modified=False,seconds=round(time.monotonic()-start,2))
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    summary={k:v for k,v in result.items() if k not in ('main','lod','combat')}
    summary.update(main=main_result['groups'],lod=lod['groups'],combat=[{k:v for k,v in x.items() if 'alias' not in k} for x in performances])
    print(json.dumps(summary),flush=True)

if __name__=='__main__':main()
