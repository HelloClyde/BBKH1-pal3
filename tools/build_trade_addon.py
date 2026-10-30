"""Extract original trade panels and emote strips into PAL3UI.PAK.

The owner supplies a retail installation and an existing H1 resource set.
Main, LOD, visual, video and audio files are retained byte for byte.
"""
from pathlib import Path
import argparse,hashlib,json,os,sys
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from build_retail_addon import Builder,image_pack
from extract_title_resources import RetailLibrary
from pal3_trade_layout import PAGE_PARTS
from pack_asset_bundle import build_asset_bundle
from pack_asset_bundle import parse_asset_bundle,bundle_path_hash
from pal3_storage import decode_storage_blob
from pal3_pack import parse_pack,build_pack,SectionPayload
from build_assets import upsert_manifest_entries,ManifestInput,ENTRY_AUDIO
from pack_audio import decode_wave_pcm,encode_audio_pcm

EMOTES=[(38,54,6),(25,57,10),(31,43,10),(82,51,3),(54,32,2),
        (31,41,4),(16,111,7),(64,46,3),(54,32,2),(49,40,8),(70,42,6)]

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--install',type=Path,required=True)
    p.add_argument('--base',type=Path,required=True)
    p.add_argument('--output',type=Path,required=True)
    a=p.parse_args();assert a.output.resolve()!=a.base.resolve()
    b=Builder(a.install,a.output);lib=RetailLibrary(b.archive)
    b.members=a.output.parent/'ui-members';b.members.mkdir(parents=True,exist_ok=True)
    preview=a.output.parent/'art-preview';preview.mkdir(parents=True,exist_ok=True)
    def write(name,im,sources):
        b.write('retail/ui/'+name+'.p3i',image_pack(im,hashlib.sha256(im.tobytes()).digest()),sources)
        im.save(preview/(name+'.png'))
    def sprite(path,w,h):
        im=lib.read(path)
        # CBitmap's occupied region is the lower-left part of padded textures.
        if im.width>=w and im.height>=h:return im.crop((0,im.height-h,w,im.height))
        return im.resize((w,h),Image.Resampling.LANCZOS)
    for name,parts in PAGE_PARTS.items():
        if name=='pawn':
            prefix='ui/assistant/deal/'
            parts=([(prefix+'flagt.tga',182,78,68,32)]+
                [(prefix+'flagm.tga',173,111+26*i,86,24) for i in range(8)]+
                [(prefix+'flagb.tga',182,318,68,11)])
        image=Image.new('RGBA',(800,600))
        for path,x,y,w,h in parts:image.alpha_composite(sprite(path,w,h),(x,y))
        write(name,image.resize((320,240),Image.Resampling.LANCZOS),[p[0] for p in parts])
    atlas=Image.new('RGBA',(512,96));sources=[]
    groups=[('subgame/hockshop/control/rawbtn',(90,26),True),
        ('ui/gamemainui/muidialog/normal/yes',(90,26),True),
        ('ui/gamemainui/muidialog/normal/no',(90,26),True),
        ('ui/gamemainui/communal/stpctl/exit',(38,48),True),
        ('ui/assistant/communal/add',(24,40),True),
        ('ui/assistant/communal/sub',(24,40),True)]
    for group,(prefix,(w,h),_) in enumerate(groups):
        for state in range(3):
            path=prefix+str(state)+'.tga';sources.append(path)
            im=sprite(path,w,h).resize((round(w*.4),round(h*.4)),Image.Resampling.LANCZOS)
            slot=group*3+state;atlas.alpha_composite(im,((slot%8)*64,(slot//8)*24))
    for path,xy,size in [('subgame/hockshop/invest/dragbar_bk.tga',(0,72),(162,15)),
        ('ui/gamemainui/communal/scroll/scrollbar0.tga',(192,72),(10,11))]:
        atlas.alpha_composite(lib.read(path).resize(size,Image.Resampling.LANCZOS),xy);sources.append(path)
    write('buttons',atlas,sources)
    for ident,(w,h,count) in enumerate(EMOTES,1):
        path=f'ui/emote/em_{ident:02d}.tga';im=lib.read(path)
        cw,ch=round(w*272/600),round(h*272/600)
        strip=Image.new('RGBA',(cw*count,ch))
        assert im.width>=w*count and im.height>=h,(path,im.size)
        for frame in range(count):
            cell=im.crop((frame*w,im.height-h,(frame+1)*w,im.height))
            strip.alpha_composite(cell.resize((cw,ch),Image.Resampling.LANCZOS),(frame*cw,0))
        write(f'emote{ident:02d}',strip,[path])
    a.output.mkdir(parents=True,exist_ok=True)
    for source in a.base.rglob('*'):
        if not source.is_file() or source.name in ('manifest.p3m','PAL3UI.PAK'):continue
        target=a.output/source.relative_to(a.base);target.parent.mkdir(parents=True,exist_ok=True)
        if not target.exists():os.link(source,target)
    sound_path='audio/sfx/wa007.p3w'
    sound=encode_audio_pcm(decode_wave_pcm(a.install/'snd/wa007.wav'))
    target=a.output/sound_path;target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(sound)
    b.entries.append(ManifestInput(ENTRY_AUDIO,sound_path,sound))
    b.records.append(dict(path=sound_path,bytes=len(sound),sha256=hashlib.sha256(sound).hexdigest(),sources=['snd/wa007.wav']))
    # Original 0x10c/0x110 effects have identical timing and texture data,
    # and differ in only a small subset of their 103645 quad records. Keep
    # every original bit while sharing the large base clip at runtime.
    raw=(a.base/'PAL3VIS.PAK').read_bytes();index={h:(o,n) for h,o,n in parse_asset_bundle(raw)}
    clips=[]
    for variant in (268,272):
        offset,size=index[bundle_path_hash(f'retail/field/effect_4_{variant}.p3i')]
        clips.append(parse_pack(decode_storage_blob(raw[offset:offset+size])))
    for kind in (0x20016,0x20018,0x20019,0x2001a):
        assert bytes(clips[0].section(kind).data)==bytes(clips[1].section(kind).data),hex(kind)
    base,target=(bytes(p.section(0x20017).data) for p in clips)
    assert len(base)==len(target) and len(base)%64==0
    indices=[i//64 for i in range(0,len(base),64) if base[i:i+64]!=target[i:i+64]]
    changed=b''.join(target[i*64:(i+1)*64] for i in indices)
    reconstructed=bytearray(base)
    for n,i in enumerate(indices):reconstructed[i*64:(i+1)*64]=changed[n*64:(n+1)*64]
    assert reconstructed==target
    stub=parse_pack(image_pack(Image.new('RGBA',(1,1)),hashlib.sha256(target).digest()))
    sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in stub.sections]
    import struct
    sections += [SectionPayload(0x2001b,struct.pack('<8I',4,268,4,272,len(base)//64,len(indices),64,1),1,32),
        SectionPayload(0x2001c,struct.pack('<'+'I'*len(indices),*indices),len(indices),4),
        SectionPayload(0x2001d,changed,len(indices),64)]
    b.write('retail/ui/effect_4_272_delta.p3i',build_pack(b'P3I\0',sections,hashlib.sha256(target).digest()),
        ['retail/field/effect_4_268.p3i','retail/field/effect_4_272.p3i'])
    # Keep textures/timing resident and page geometry in 64-frame intervals.
    # A whole 6.7 MiB clip can exceed H1's largest free native heap block.
    original=clips[0];frames=list(struct.iter_unpack('<2I',original.section(0x20016).data));chunk_frames=64
    sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in original.sections if s.type!=0x20017]
    sections.append(SectionPayload(0x2001e,struct.pack('<4I',chunk_frames,len(frames),len(base)//64,1),1,16))
    b.write('retail/ui/effect_4_268_base.p3i',build_pack(b'P3I\0',sections,hashlib.sha256(base).digest()),['retail/field/effect_4_268.p3i'])
    for chunk,first in enumerate(range(0,len(frames),chunk_frames)):
        selected=frames[first:first+chunk_frames];start=selected[0][0];end=selected[-1][0]+selected[-1][1]
        draw=base[start*64:end*64]
        sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in stub.sections]
        sections += [SectionPayload(0x2001f,struct.pack('<4I',first,len(selected),start,end-start),1,16),
            SectionPayload(0x20017,draw,end-start,64)]
        b.write(f'retail/ui/fx268_{chunk}.p3i',build_pack(b'P3I\0',sections,hashlib.sha256(draw).digest()),['retail/field/effect_4_268.p3i'])
    manifest=upsert_manifest_entries((a.base/'manifest.p3m').read_bytes(),b.entries)
    bundle,members=build_asset_bundle(b.members)
    (a.output/'PAL3UI.PAK').write_bytes(bundle);(a.output/'manifest.p3m').write_bytes(manifest)
    report=dict(records=b.records,members=len(members),bytes=len(bundle),
        shared_effect=dict(base_quads=len(base)//64,changed_quads=len(indices),bit_exact=True),
        bundle_sha256=hashlib.sha256(bundle).hexdigest(),manifest_sha256=hashlib.sha256(manifest).hexdigest())
    (a.output.parent/'addon.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf8')
    print(json.dumps({k:v for k,v in report.items() if k!='records'}))
if __name__=='__main__':main()
