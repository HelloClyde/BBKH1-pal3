"""Build small, independently installable battle channels and Bink resources.

Existing PAKs remain untouched. Channel files have distinct logical names, so
bank-first resource lookup cannot shadow these loose incremental updates.
"""
from pathlib import Path
import argparse,hashlib,json,shutil,struct,sys,zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
import build_assets as b
from pal3_pack import parse_pack,build_pack,SectionPayload
from pal3_storage import decode_storage_blob
from bake_skill_controls import SkillResources
from pal3_combo_actor import ACTOR_IDS
from pal3_combo_weapon import export_nodes,OriginalExportNodeSampler
from pal3_formats import CpkArchive,LzoDecoder
from pal3_convert import locate_lzo

class WeaponMatrices:
    def __init__(self,install,runtime):
        self.archive=CpkArchive(install/'basedata/basedata.cpk',LzoDecoder(locate_lzo(None)))
        self.sampler=OriginalExportNodeSampler(runtime,install/'gbengine.dll')
        self.nodes={};self.samples={}
    def matrix(self,actor,action,hand,seconds):
        key=actor,action
        if key not in self.nodes:
            raw=self.archive.read(f'role/{actor}/z{action:02d}.mv3');duration,nodes=export_nodes(raw)
            self.nodes[key]=(duration,{hand:self.sampler.create(nodes[name])for hand,name in
                enumerate(('tag_weapon1','tag_weapon2'))if name in nodes})
        duration,nodes=self.nodes[key]
        if hand not in nodes:return None
        tick=min(max(0,(seconds*4800+32768)//65536),max(0,duration-4))
        cache=actor,action,hand,tick
        if cache not in self.samples:
            matrix=self.sampler.sample(nodes[hand],tick)
            self.samples[cache]=struct.pack('<12i',*(round(v*65536)for v in matrix))
        return self.samples[cache]
    def sections(self,pack):
        info=bytes(pack.section(0x20040).data);meta=struct.unpack('<8I',info)
        roles=[r for r in range(11)if meta[3]&(1<<r)]
        actors=bytearray(pack.section(0x20041).data);bones=bytearray()
        for row in range(len(actors)//32):
            role=roles[row%len(roles)];flags=actors[row*32+19]
            action=struct.unpack_from('<H',actors,row*32+16)[0];seconds=struct.unpack_from('<I',actors,row*32+20)[0]
            for hand in range(2):
                bit=4 if hand==0 else 2
                matrix=self.matrix(ACTOR_IDS[role],action,hand,seconds)if role<5 and flags&1 and flags&bit else None
                if role<5 and flags&1 and flags&bit and matrix is None:flags&=~bit
                bones.extend(matrix or bytes(48))
            actors[row*32+19]=flags
        cameras=bytes(pack.section(0x20042).data);native=bytes(pack.section(0x20044).data)
        crc=zlib.crc32(info+actors+cameras+native+bones)
        return [SectionPayload(0x20040,info,1,32),SectionPayload(0x20041,bytes(actors),len(actors)//32,32),
            SectionPayload(0x20042,cameras,len(cameras)//32,32),SectionPayload(0x20044,native,len(native)//8,8),
            SectionPayload(0x20045,bytes(bones),len(bones)//96,96),SectionPayload(0x20043,struct.pack('<I',crc),1,4)]

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('base','controls','clips','movies','output','install','runtime'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--device-manifest',type=Path);a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
    report=json.loads((a.controls/'verification.json').read_text(encoding='utf8'))
    if not report['ok']:raise ValueError('incomplete control captures')
    entries=[];files=[];baseline=(a.base/'manifest.p3m').read_bytes();weapons=WeaponMatrices(a.install,a.runtime)
    def write(name,data,entry):
        target=a.output/name;target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(data)
        entries.append(entry);files.append(dict(path=name,bytes=len(data),sha256=hashlib.sha256(data).hexdigest()))
    for row in report['groups']:
        source=(a.controls/f'{row["group"]}.p3i').read_bytes()
        if hashlib.sha256(source).hexdigest()!=row['sha256']:raise ValueError('capture hash mismatch')
        pack=parse_pack(source);sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags)
            for s in pack.sections if 0x20040<=s.type<=0x20044]
        if len(sections)!=5:raise ValueError('missing control channel')
        data=build_pack(b'P3I\0',weapons.sections(pack),pack.source_sha256);name=f'retail/battle/{row["group"]}.p3i'
        write(name,data,b.ManifestInput(b.ENTRY_IMAGE,name,data))
    movie_report=json.loads((a.movies/'verification.json').read_text(encoding='utf8'))
    if not movie_report['ok'] or len(movie_report['groups'])!=7:raise ValueError('incomplete Bink verification')
    for row in movie_report['groups']:
        name=row['video']['name']
        for path,kind in ((f'movie/{name}.p3v',b.ENTRY_MOVIE),(f'audio/movie/{name}.p3w',b.ENTRY_AUDIO)):
            data=(a.base/path).read_bytes();write(path,data,b.ManifestInput(kind,path,data))
        path=f'retail/effects/{row["group"]}.p3i';data=SkillResources(a.base).read(path)
        write(path,data,b.ManifestInput(b.ENTRY_IMAGE,path,data))
    clip_root=a.clips
    clip_manifest=(clip_root/'manifest.p3m').read_bytes()
    for actor,action,path,flags,vertices in sorted(b.decode_manifest_actor_entries(clip_manifest)):
        source=clip_root/path
        if not source.exists():continue
        data=decode_storage_blob(source.read_bytes())
        write(path,source.read_bytes(),b.ManifestInput(b.ENTRY_ACTOR,path,data,actor_id=actor,action=action,actor_vertex_count=vertices))
    manifest=b.upsert_manifest_entries(baseline,entries);(a.output/'manifest.p3m').write_bytes(manifest)
    device_sha=None
    if a.device_manifest:
        device=b.upsert_manifest_entries(a.device_manifest.read_bytes(),entries)
        (a.output.parent/'device-manifest.p3m').write_bytes(device);device_sha=hashlib.sha256(device).hexdigest()
    result=dict(ok=True,control_groups=len(report['groups']),files=files,total_bytes=sum(r['bytes']for r in files)+len(manifest),
        manifest_sha256=hashlib.sha256(manifest).hexdigest(),device_manifest_sha256=device_sha,weapon_matrices=len(weapons.samples))
    (a.output.parent/'patch-verification.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf8')
    print(json.dumps({k:v for k,v in result.items()if k!='files'}))
if __name__=='__main__':main()
