"""Merge verified owned skill captures into a bank with random-access frames."""
from pathlib import Path
import argparse,hashlib,json,struct,sys,zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from pal3_pack import parse_pack,build_pack,SectionPayload
from pal3_storage import decode_storage_blob
from build_music_addon import merge_sidecar
from build_assets import ManifestInput,upsert_manifest_entries

def stream_blob(stored):
    pack=parse_pack(decode_storage_blob(stored))
    types=(0x20015,0x20020,0x20021,0x20018,0x20019,0x2001a)
    parts=[pack.section(t) for t in types]
    crc=0
    for i in (0,1,3,4,5):crc=zlib.crc32(parts[i].data,crc)
    sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags) for s in pack.sections if s.type!=0x20022]
    sections.append(SectionPayload(0x20022,struct.pack('<I',crc),1,4))
    frames=list(struct.iter_unpack('<4I',parts[1].data))
    peak=max((f[2] for f in frames),default=0)
    resident=sum(len(parts[i].data) for i in (1,3,4,5))+max((f[1] for f in frames),default=0)+peak*64
    return build_pack(b'P3I\0',sections,pack.source_sha256),resident

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('base','output'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--reports',type=Path,nargs='+',required=True)
    p.add_argument('--groups',type=int,nargs='+')
    a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
    rows={}
    for path in a.reports:
        report=json.loads(path.read_text(encoding='utf8'))
        if not report['complete']:raise ValueError('Capture job is still running: '+str(path))
        for row in report['passed']:
            source=path.parent/'PAL3'/row['path']
            if hashlib.sha256(source.read_bytes()).hexdigest()!=row['sha256']:raise ValueError('Capture hash mismatch')
            rows[row['group']]=(source,row)
    groups=sorted(a.groups or rows)
    files={};entries=[];stats=[]
    for group in groups:
        source,row=rows[group];data,resident=stream_blob(source.read_bytes());name=f'retail/effects/{group}.p3i'
        files[name]=data;entries.append(ManifestInput(6,name,data))
        stats.append(dict(group=group,frames=row['frames'],resident_bytes=resident,size=len(data),sha256=hashlib.sha256(data).hexdigest()))
    manifest=(a.base/'manifest.p3m').read_bytes()
    merge_sidecar(a.base,manifest,files,a.output,raw_members=files)
    manifest=upsert_manifest_entries(manifest,entries);(a.output/'manifest.p3m').write_bytes(manifest)
    report=dict(ok=True,groups=stats,maximum_resident_bytes=max(s['resident_bytes'] for s in stats),
        manifest_sha256=hashlib.sha256(manifest).hexdigest(),vis_sha256=hashlib.sha256((a.output/'PAL3VIS.PAK').read_bytes()).hexdigest())
    (a.output.parent/'skill-addon-report.json').write_text(json.dumps(report,indent=2),encoding='utf8')
    print(json.dumps({k:v for k,v in report.items() if k!='groups'}),flush=True)
if __name__=='__main__':main()
