"""Reversible byte-plane sampling only: requires a new loader, not deployable."""
import argparse,array,hashlib,json,mmap,struct,sys,time
from pathlib import Path
import lz4.block
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'));sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from audit_remaining_storage import decode
from pack_asset_bundle import BUNDLE_HEADER,BUNDLE_RECORD,bundle_path_hash
from pal3_pack import parse_pack,SectionType

def delta_frames(data,offset,size,words_per_frame,inverse=False):
    values=array.array('H');values.frombytes(data[offset:offset+size])
    assert sys.byteorder=='little'
    order=range(words_per_frame,len(values)) if inverse else range(len(values)-1,words_per_frame-1,-1)
    for i in order:values[i]=(values[i]+values[i-words_per_frame] if inverse else values[i]-values[i-words_per_frame])&65535
    return data[:offset]+values.tobytes()+data[offset+size:]

def shuffle(data,width,inverse=False):
    out=bytearray()
    for pos in range(0,len(data),32768):
        block=data[pos:pos+32768];n=len(block)//width*width;tail=block[n:];block=block[:n]
        if inverse:
            dst=bytearray(n);stride=n//width
            for lane in range(width):dst[lane::width]=block[lane*stride:(lane+1)*stride]
            out.extend(dst)
        else:
            for lane in range(width):out.extend(block[lane::width])
        out.extend(tail)
    return bytes(out)

def sample(path,selections):
    results=[]
    with path.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as mm:
        _,_,n,index,_,_=BUNDLE_HEADER.unpack_from(mm);entries=[BUNDLE_RECORD.unpack_from(mm,index+i*12) for i in range(n)]
        for label,key in selections(entries):
            _,at,size=next(e for e in entries if e[0]==key);raw=decode(mm[at:at+size])
            base=lz4.block.compress(raw,mode='high_compression',compression=12,store_size=False)
            row=dict(sample=label,raw_bytes=len(raw),current_stored_bytes=size,hc_bytes=16+len(base),trials=[])
            for width in (2,4):
                started=time.monotonic();shuffled=shuffle(raw,width)
                block=lz4.block.compress(shuffled,mode='high_compression',compression=12,store_size=False)
                restored=shuffle(lz4.block.decompress(block,uncompressed_size=len(raw)),width,True)
                assert restored==raw
                row['trials'].append(dict(lane_bytes=width,stored_bytes=20+len(block),extra_saved_vs_hc=16+len(base)-20-len(block),
                    all_bytes_equal=True,pc_seconds=round(time.monotonic()-started,3)))
            if raw[:4]==b'P3A\0':
                pack=parse_pack(raw);info=pack.section(SectionType.ACTOR_INFO);frames=pack.section(SectionType.ACTOR_FRAMES)
                nf,nv,*_=struct.unpack('<6I',info.data);assert frames.size==nf*nv*6
                delta=delta_frames(raw,frames.offset,frames.size,nv*3)
                encoded=lz4.block.compress(delta,mode='high_compression',compression=12,store_size=False)
                restored=delta_frames(lz4.block.decompress(encoded,uncompressed_size=len(raw)),frames.offset,frames.size,nv*3,True)
                assert restored==raw
                row['delta_frames']=dict(stored_bytes=20+len(encoded),extra_saved_vs_hc=16+len(base)-20-len(encoded),all_bytes_equal=True)
            results.append(row);print(json.dumps(row),flush=True)
    return results

def main():
    p=argparse.ArgumentParser();p.add_argument('--pak',type=Path,required=True);p.add_argument('--list',type=Path,required=True)
    p.add_argument('--lod',type=Path,required=True);p.add_argument('--output',type=Path,default=ROOT/'build/shuffle-storage-samples.json');a=p.parse_args()
    names={bundle_path_hash(l.split('\t')[0]):l.split('\t')[0] for l in a.list.read_text(encoding='utf-8').splitlines()}
    def main_selection(entries):
        scenes=[('Q01/b',bundle_path_hash('scene/Q01_b.p3s')),('Q09/c',bundle_path_hash('scene/Q09_c.p3s')),('M01/2',bundle_path_hash('scene/M01_2.p3s'))]
        actors=sorted((e for e in entries if names[e[0]].startswith('role/')),key=lambda e:e[2])
        return scenes+[(names[e[0]],e[0]) for e in (actors[len(actors)//2],actors[-1])]
    def lod_selection(entries):
        rows=sorted(entries,key=lambda e:e[2]);return [('LOD median',rows[len(rows)//2][0]),('LOD largest',rows[-1][0])]
    rows=sample(a.pak,main_selection)+sample(a.lod,lod_selection)
    result=dict(samples=rows,requires_new_loader=True,runtime_performance_verified=False,
        installed_files_changed=False,not_a_complete_resource_size_estimate=True)
    a.output.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')

if __name__=='__main__':main()
