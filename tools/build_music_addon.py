"""Extract retail scene/battle music rules and missing tracks from owned data."""
from pathlib import Path
import argparse,hashlib,json,re,struct,sys,tempfile
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from pal3_formats import CpkArchive,LzoDecoder
from pal3_convert import locate_lzo
from pal3_pack import parse_pack,build_pack,SectionPayload
from pal3_storage import encode_storage_blob
from pack_asset_bundle import parse_asset_bundle,build_asset_bundle,bundle_path_hash
from build_assets import ManifestInput,upsert_manifest_entries,decode_manifest_file_entries,ENTRY_AUDIO
from build_retail_addon import image_pack
from pack_audio import decode_mp3_pcm,encode_audio_pcm
from PIL import Image

def parse_music_rules(raw):
    category=None;rules=[];seen=set()
    for line in raw.decode('gbk').splitlines():
        line=line.split(';',1)[0].split('//',1)[0].strip()
        begin=re.fullmatch(r'BEGIN\s*,\s*(scene|combat)',line,re.I)
        if begin:category=int(begin[1].lower()=='combat');continue
        if line.upper()=='END':category=None;continue
        if not line:continue
        row=re.fullmatch(r'([a-z0-9_]+)\s+\$([a-z0-9]+)&',line,re.I)
        if category is None or not row:raise ValueError('Invalid music rule: '+line)
        key,song=(x.lower() for x in row.groups())
        if len(key)>=24 or len(song)>=8 or (song!='none' and not re.fullmatch(r'pi\d\d[a-z]?',song)):
            raise ValueError('Music rule exceeds runtime format')
        if (category,key) in seen:raise ValueError('Duplicate music rule')
        seen.add((category,key));rules.append((key,song,category))
    if not rules or len(rules)>128:raise ValueError('Invalid music rule count')
    return rules

def merge_sidecar(base,manifest,files,output,*,raw_members=()):
    old=(base/'PAL3VIS.PAK').read_bytes()
    by_hash={h:old[o:o+n] for h,o,n in parse_asset_bundle(old)}
    names=decode_manifest_file_entries(manifest)
    known={bundle_path_hash(n):n for n in names if n.startswith('retail/')}
    if not set(by_hash)<=set(known):raise ValueError('Uncatalogued VIS entries')
    members={known[h]:data for h,data in by_hash.items()}
    members.update({name:data if name in raw_members else encode_storage_blob(data) for name,data in files.items()})
    with tempfile.TemporaryDirectory(prefix='music-sidecar-',dir=output.parent) as directory:
        root=Path(directory)
        for name,data in members.items():
            if not name.startswith('retail/') or '..' in Path(name).parts:raise ValueError('Unsafe sidecar member')
            file=root/name;file.parent.mkdir(parents=True,exist_ok=True);file.write_bytes(data)
        bundle,_=build_asset_bundle(root)
    (output/'PAL3VIS.PAK').write_bytes(bundle)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('install','base','output'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--ffmpeg',type=Path)
    a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
    if a.output.resolve()==a.base.resolve():raise ValueError('Use a separate output directory')
    lzo=LzoDecoder(locate_lzo(None))
    archive=CpkArchive(a.install/'basedata/basedata.cpk',lzo)
    raw=archive.read('datascript/music.txt');rules=parse_music_rules(raw)
    stub=parse_pack(image_pack(Image.new('RGBA',(1,1)),hashlib.sha256(raw).digest()))
    sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in stub.sections]
    data=b''.join(struct.pack('<24s8sI',key.encode(),song.encode(),kind) for key,song,kind in rules)
    sections.append(SectionPayload(0x90001,data,len(rules),36))
    name='retail/music/rules.p3i';blob=build_pack(b'P3I\0',sections,hashlib.sha256(raw).digest())
    manifest=(a.base/'manifest.p3m').read_bytes();entries=[ManifestInput(6,name,blob)]
    merge_sidecar(a.base,manifest,{name:blob},a.output)
    missing=sorted({song for _,song,_ in rules if song!='none' and not (a.base/f'audio/music/{song}.p3w').is_file()})
    music=CpkArchive(a.install/'music/music.cpk',lzo) if missing else None
    for song in missing:
        audio=encode_audio_pcm(decode_mp3_pcm(music.read(f'music/{song}.mp3'),a.ffmpeg),loop=True)
        name=f'audio/music/{song}.p3w';out=a.output/name;out.parent.mkdir(parents=True,exist_ok=True);out.write_bytes(audio)
        entries.append(ManifestInput(ENTRY_AUDIO,name,audio))
        print('music extracted '+song,flush=True)
    manifest=upsert_manifest_entries(manifest,entries)
    (a.output/'manifest.p3m').write_bytes(manifest)
    report=dict(ok=True,rules=len(rules),source_sha256=hashlib.sha256(raw).hexdigest(),added_music=missing,
                manifest_sha256=hashlib.sha256(manifest).hexdigest(),vis_sha256=hashlib.sha256((a.output/'PAL3VIS.PAK').read_bytes()).hexdigest())
    (a.output.parent/'music-report.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf8')
    print(json.dumps(report),flush=True)
if __name__=='__main__':main()
