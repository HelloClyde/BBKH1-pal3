"""Reduce installed PAK size with existing P3Z1 scene storage, losslessly.

Non-scene members and already compressed members stay byte-identical. No game
manifest, resource ID, renderer, texture or animation is changed.
"""
import argparse,hashlib,json,mmap,struct,sys,time
from pathlib import Path
import lz4.block
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pack_asset_bundle import BUNDLE_HEADER,BUNDLE_RECORD,bundle_path_hash,parse_asset_bundle
from pal3_storage import STORAGE_HEADER,STORAGE_MAGIC

def sha(data):return hashlib.sha256(data).hexdigest()
def unpack(data):
    if data[:4]!=STORAGE_MAGIC:return data
    magic,version,rawsize,size=STORAGE_HEADER.unpack_from(data)
    assert version==1 and size==len(data)-16
    return lz4.block.decompress(data[16:],uncompressed_size=rawsize)

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=Path,required=True)
    p.add_argument('--output',type=Path,default=ROOT/'build/device-compact/PAL3.PAK');a=p.parse_args()
    out=a.output.resolve()
    if not out.is_relative_to((ROOT/'build').resolve()) or out==a.source.resolve():raise ValueError('Use separate ignored build output')
    out.parent.mkdir(parents=True,exist_ok=True)
    names={bundle_path_hash(line.split('\t')[0]):line.split('\t')[0] for line in a.source.with_name('PAL3.PAK.LST').read_text(encoding='utf-8').splitlines()}
    rows=[];changed=[];samples={};start=time.monotonic()
    with a.source.open('rb') as src,mmap.mmap(src.fileno(),0,access=mmap.ACCESS_READ) as mm,out.open('wb+') as dst:
        magic,version,count,index,data_start,total=BUNDLE_HEADER.unpack_from(mm)
        assert magic==b'P3R1' and total==len(mm)
        dst.write(bytes(data_start))
        for i in range(count):
            key,at,size=BUNDLE_RECORD.unpack_from(mm,index+i*BUNDLE_RECORD.size)
            old=mm[at:at+size];data=old;name=names[key]
            if old[:4]==b'P3S\0':
                block=lz4.block.compress(old,mode='high_compression',compression=12,store_size=False)
                wrapped=STORAGE_HEADER.pack(STORAGE_MAGIC,1,len(old),len(block))+block
                if len(wrapped)<len(old):
                    assert unpack(wrapped)==old,name
                    data=wrapped;changed.append(dict(path=name,before=size,after=len(data),decoded_sha256=sha(old)))
                    lower=name.lower()
                    for label,pattern in [('q01','q01_b'),('q09','q09_c'),('m01','m01_2')]:
                        if Path(lower).stem==pattern:
                            sample=out.parent/'benchZ'/(label+'.p3s');sample.parent.mkdir(exist_ok=True);sample.write_bytes(data)
                            samples[label]=dict(path=name,compressed_file=str(sample.relative_to(out.parent)),raw_bytes=len(old),stored_bytes=len(data),decoded_sha256=sha(old))
            while dst.tell()&3:dst.write(b'\0')
            rows.append((key,dst.tell(),len(data)));dst.write(data)
        end=dst.tell();dst.seek(0);dst.write(BUNDLE_HEADER.pack(magic,version,count,index,data_start,end))
        dst.seek(index)
        for row in rows:dst.write(BUNDLE_RECORD.pack(*row))
    with a.source.open('rb') as src,out.open('rb') as dst,mmap.mmap(src.fileno(),0,access=mmap.ACCESS_READ) as original,mmap.mmap(dst.fileno(),0,access=mmap.ACCESS_READ) as compact:
        parsed=parse_asset_bundle(compact);assert len(parsed)==count
        for i,(key,at,size) in enumerate(parsed):
            oldkey,oldat,oldsize=BUNDLE_RECORD.unpack_from(original,index+i*BUNDLE_RECORD.size)
            newblob=compact[at:at+size];oldblob=original[oldat:oldat+oldsize]
            # Retained legacy P3Z streams can omit the strict LZ4 final
            # literals. They are byte-identical, not re-encoded by this tool.
            assert key==oldkey and (newblob==oldblob or (oldblob[:4]==b'P3S\0' and unpack(newblob)==oldblob)),names[key]
        digest=sha(compact)
    report=dict(ok=True,format='existing P3Z1/LZ4, scenes only',before=a.source.stat().st_size,after=out.stat().st_size,
        saved_bytes=a.source.stat().st_size-out.stat().st_size,sha256=digest,members=count,
        changed_scenes=len(changed),all_decoded_members_byte_identical=True,manifest_unchanged=True,
        runtime_bda_modified=False,performance_verified=False,samples=samples,changed=changed,seconds=round(time.monotonic()-start,2))
    out.with_suffix('.storage.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in report.items() if k!='changed'}),flush=True)

if __name__=='__main__':main()
