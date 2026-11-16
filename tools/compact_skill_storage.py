"""Losslessly share skill textures and encode independent 32-quad frames.

Input is a complete converted resource tree. Output is a fresh VIS/manifest
patch; source data is never modified and no frame depends on another frame.
"""
from pathlib import Path
import argparse,hashlib,json,struct,sys,time,zlib
import lz4.block
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from pal3_pack import parse_pack,build_pack,SectionPayload
from pack_asset_bundle import parse_asset_bundle,bundle_path_hash
from build_assets import decode_manifest_file_entries,ManifestInput,upsert_manifest_entries
from build_music_addon import merge_sidecar

SHUFFLE32=0x80000000
REFS,TAG=0x20023,0x20024
POOL_INFO,POOL_ROWS,POOL_DATA,POOL_CRC=range(0x90010,0x90014)
POOL_NAME='retail/effects/textures.p3i'

def crc(data):return zlib.crc32(data)&0xffffffff
def compress(data):return lz4.block.compress(data,store_size=False,mode='high_compression',compression=12)

def shuffle32(raw):
    raw+=bytes((-len(raw))%2048)
    return b''.join(raw[at+lane:at+2048:64] for at in range(0,len(raw),2048) for lane in range(64))

def unshuffle32(raw,count):
    if len(raw)%2048:raise ValueError('Truncated shuffled block')
    out=bytearray(len(raw))
    for at in range(0,len(raw),2048):
        for lane in range(64):out[at+lane:at+2048:64]=raw[at+lane*32:at+(lane+1)*32]
    return bytes(out[:count*64])

def texture_keys(pack):
    pixels=pack.section(0x20019).data;alpha=pack.section(0x2001a).data
    result=[];cursor=0
    for w,h,first_pixel,first_alpha,flags,reserved in struct.iter_unpack('<6I',pack.section(0x20018).data):
        if not w or not h or w>2048 or h>2048 or flags or reserved or first_pixel!=cursor or first_alpha!=cursor:
            raise ValueError('Noncanonical skill texture layout')
        n=w*h;px=bytes(pixels[first_pixel*2:(first_pixel+n)*2]);a=bytes(alpha[first_alpha:first_alpha+n])
        if len(px)!=n*2 or len(a)!=n:raise ValueError('Truncated skill texture')
        result.append(((w,h,hashlib.sha256(px+a).digest()),px,a));cursor+=n
    if cursor*2!=len(pixels) or cursor!=len(alpha):raise ValueError('Unused texture bytes')
    return result

def make_pool(registry):
    tag=hashlib.sha256();records=bytearray();payload=bytearray();indices={};stats=[]
    for key,(pixels,alpha) in sorted(registry.items()):
        w,h,digest=key;indices[key]=len(indices)
        tag.update(struct.pack('<2I',w,h)+pixels+alpha)
        parts=[];codecs=0
        for i,raw in enumerate((pixels,alpha)):
            encoded=compress(raw)
            if len(encoded)<len(raw) and len(encoded)<=1048576:codecs|=1<<i
            else:encoded=raw
            parts.append(encoded)
        start=len(payload);payload.extend(parts[0]);second=len(payload);payload.extend(parts[1])
        records.extend(struct.pack('<12I',w,h,start,len(parts[0]),len(pixels),crc(pixels),
            second,len(parts[1]),len(alpha),crc(alpha),codecs,0))
        stats.append(dict(id=indices[key],width=w,height=h,raw_bytes=len(pixels)+len(alpha),stored_bytes=sum(map(len,parts))))
    digest=tag.digest();info=struct.pack('<4I32s',1,len(indices),0,0,digest)
    metadata_crc=crc(info+records)
    blob=build_pack(b'P3I\0',[SectionPayload(POOL_INFO,info,1,48),SectionPayload(POOL_ROWS,bytes(records),len(indices),48),
        SectionPayload(POOL_DATA,bytes(payload),len(payload),1),SectionPayload(POOL_CRC,struct.pack('<I',metadata_crc),1,4)],digest)
    return blob,indices,digest,stats

def compact_group(raw,indices,tag,*,shuffle=True,min_saving=128):
    p=parse_pack(raw);parts={s.type:s for s in p.sections};clip=struct.unpack('<4I',parts[0x20015].data)
    if clip[0]!=6 or clip[2]:raise ValueError('Input must use the original independent-frame skill format')
    table=bytearray();geometry=bytearray();seen={};shuffled=0;raw_bytes=0;scratch=0;quads=0
    source=parts[0x20021].data
    for at,size,count,checksum in struct.iter_unpack('<4I',parts[0x20020].data):
        if not count:
            if size or checksum:raise ValueError('Nonempty blank frame')
            table.extend(struct.pack('<4I',len(geometry),0,0,0));continue
        if count>8192 or at+size>len(source):raise ValueError('Frame exceeds limits')
        old=bytes(source[at:at+size]);decoded=lz4.block.decompress(old,uncompressed_size=count*64)
        if crc(decoded)!=checksum:raise ValueError('Source frame CRC mismatch')
        best=compress(decoded)
        if len(best)>=len(old):best=old
        flags=0
        if shuffle:
            planes=shuffle32(decoded);encoded=compress(planes)
            if len(best)-len(encoded)>=min_saving and len(encoded)*8<=len(best)*7:
                restored=unshuffle32(lz4.block.decompress(encoded,uncompressed_size=len(planes)),count)
                if restored!=decoded:raise ValueError('Shuffled frame changed decoded bytes')
                best=encoded;flags=SHUFFLE32;shuffled+=1;scratch=max(scratch,len(planes))
        if not flags and lz4.block.decompress(best,uncompressed_size=len(decoded))!=decoded:raise ValueError('Frame changed')
        key=(flags,count,best)
        if key not in seen:seen[key]=len(geometry);geometry.extend(best)
        table.extend(struct.pack('<4I',seen[key],len(best)|flags,count,checksum))
        raw_bytes+=len(decoded);quads+=count
    refs=b''.join(struct.pack('<I',indices[key]) for key,_,_ in texture_keys(p))
    new_clip=struct.pack('<4I',7,clip[1],0,clip[3]);textures=bytes(parts[0x20018].data)
    checksum=crc(new_clip+table+textures+refs+tag)
    replacement={0x20015:new_clip,0x20020:bytes(table),0x20021:bytes(geometry)}
    sections=[SectionPayload(s.type,replacement.get(s.type,bytes(s.data)),len(geometry) if s.type==0x20021 else s.count,s.stride,s.flags)
        for s in p.sections if s.type not in (0x20019,0x2001a,0x20022)]
    sections += [SectionPayload(REFS,refs,len(refs)//4,4),SectionPayload(TAG,tag,1,32),SectionPayload(0x20022,struct.pack('<I',checksum),1,4)]
    blob=build_pack(p.magic,sections,p.source_sha256,flags=p.flags)
    return blob,dict(group=clip[1],frames=clip[3],shuffled_frames=shuffled,geometry_before=len(source),geometry_after=len(geometry),
        scratch_bytes=scratch,decoded_frame_bytes=raw_bytes,quads=quads,before=len(raw),after=len(blob))

def build(base,output,*,shuffle=True,min_saving=128):
    base=base.resolve();output=output.resolve()
    if output==base or base in output.parents or output in base.parents:raise ValueError('Use a separate output tree')
    output.mkdir(parents=True,exist_ok=True)
    if any(output.iterdir()):raise ValueError('Output directory must be empty')
    started=time.monotonic();manifest=(base/'manifest.p3m').read_bytes();bank=(base/'PAL3VIS.PAK').read_bytes()
    names={bundle_path_hash(n):n for n in decode_manifest_file_entries(manifest)}
    groups={};registry={};references=0
    for key,at,size in parse_asset_bundle(bank):
        name=names[key]
        if name.startswith('retail/effects/') and Path(name).stem.isdecimal():
            raw=bank[at:at+size];groups[name]=raw
            for key,pixels,alpha in texture_keys(parse_pack(raw)):
                if key in registry and registry[key]!=(pixels,alpha):raise ValueError('Texture digest collision')
                registry[key]=(pixels,alpha);references+=1
    if not groups:raise ValueError('No original skill groups')
    pool,indices,tag,textures=make_pool(registry)
    files={POOL_NAME:pool};entries=[ManifestInput(6,POOL_NAME,pool)];stats=[]
    for name,raw in sorted(groups.items()):
        blob,row=compact_group(raw,indices,tag,shuffle=shuffle,min_saving=min_saving)
        files[name]=blob;entries.append(ManifestInput(6,name,blob));stats.append(row)
        if len(stats)%24==0:print(json.dumps(dict(groups=len(stats),seconds=round(time.monotonic()-started,1))),flush=True)
    merge_sidecar(base,manifest,files,output,raw_members=files)
    manifest=upsert_manifest_entries(manifest,entries);(output/'manifest.p3m').write_bytes(manifest)
    vis=(output/'PAL3VIS.PAK').read_bytes()
    report=dict(ok=True,format=7,shuffle=shuffle,source_vis_sha256=hashlib.sha256(bank).hexdigest(),
        vis_sha256=hashlib.sha256(vis).hexdigest(),manifest_sha256=hashlib.sha256(manifest).hexdigest(),
        vis_before=len(bank),vis_after=len(vis),saved=len(bank)-len(vis),groups=stats,textures=textures,
        texture_references=references,unique_textures=len(registry),pool_bytes=len(pool),
        shuffled_frames=sum(s['shuffled_frames'] for s in stats),maximum_frame_scratch=max(s['scratch_bytes'] for s in stats),
        all_decoded_bytes_identical=True,hardware_verified=False,device_modified=False,seconds=round(time.monotonic()-started,2))
    (output.parent/'compact-report.json').write_text(json.dumps(report,indent=2),encoding='utf8')
    print(json.dumps({k:v for k,v in report.items() if k not in ('groups','textures')}),flush=True)
    return report

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--base',type=Path,required=True);p.add_argument('--output',type=Path,required=True)
    p.add_argument('--no-shuffle',action='store_true');p.add_argument('--min-saving',type=int,default=128)
    a=p.parse_args()
    if a.min_saving<0:p.error('--min-saving must be nonnegative')
    build(a.base,a.output,shuffle=not a.no_shuffle,min_saving=a.min_saving)
