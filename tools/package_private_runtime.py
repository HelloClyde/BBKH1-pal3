"""Prepare explicit runtime assets for an owner-authorized Release.

Never reads a save directory or includes build logs. Keep this output separate
from dist/, which remains the independently audited source-only CI output.
"""
import argparse
import hashlib
import json
import shutil
import subprocess
import zipfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
DATA='应用/数据/游戏/PAL3/'

def sha(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def load(path):return json.loads(path.read_text(encoding='utf-8'))

def archive(path,entries):
    expected={name:dict(size=p.stat().st_size,sha256=sha(p)) for p,name in entries}
    with zipfile.ZipFile(path,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=6) as z:
        for p,name in entries:
            info=zipfile.ZipInfo(name,date_time=(2026,10,27,0,0,0))
            info.compress_type=zipfile.ZIP_DEFLATED;info.external_attr=0o100644<<16
            with p.open('rb') as src,z.open(info,'w',force_zip64=True) as dst:shutil.copyfileobj(src,dst)
    with zipfile.ZipFile(path) as z:
        assert set(z.namelist())==set(expected) and len(z.namelist())==len(expected)
        for name,entry in expected.items():
            with z.open(name) as stream:assert hashlib.file_digest(stream,'sha256').hexdigest()==entry['sha256'],name
            assert z.getinfo(name).file_size==entry['size'],name
    return dict(name=path.name,bytes=path.stat().st_size,sha256=sha(path),members=expected)

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    for name in ('bda','resources','lod','hardware-proof','drive-proof'):
        ap.add_argument('--'+name,type=Path,required=True)
    ap.add_argument('--resource-manifest',type=Path)
    ap.add_argument('--storage-proof',type=Path,help='Verified installed resource inventory with per-file SHA-256')
    ap.add_argument('--output-dir',type=Path,default=ROOT/'build/runtime-release')
    a=ap.parse_args();out=a.output_dir.resolve()
    if not out.is_relative_to((ROOT/'build').resolve()):raise ValueError('Runtime output must stay under ignored build/')
    out.mkdir(parents=True,exist_ok=True);version=(ROOT/'VERSION').read_text().strip()
    hw,drives=load(a.hardware_proof),load(a.drive_proof);bda_sha=sha(a.bda)
    assert hw['ok'] and hw['bda_sha256']==bda_sha and hw['native_first_save'] and hw['native_cold_title_load']
    assert drives['ok'] and drives['bda_sha256']==bda_sha
    assert {'a-only','b-only','both-prefer-b','partial-b-no-mixing'} <= {c['label'] for c in drives['cases'] if c['ok']}
    entries=[];resource_root=a.resources.resolve()
    storage=load(a.storage_proof) if a.storage_proof else None
    if storage:
        assert storage['ok'] and storage['all_248_files_sha256_match'] and storage['resource_files']==248
        assert storage['bda_unchanged']
        records=[dict(path=DATA+x['relative'],size=x['size'],sha256=x['sha256'])
                 for x in storage['files'] if x['relative']!='PAL3LOD.PAK']
        expected_bytes=storage['installed_resource_bytes']-a.lod.stat().st_size
        lod_record=next(x for x in storage['files'] if x['relative']=='PAL3LOD.PAK')
        assert a.lod.stat().st_size==lod_record['size'] and sha(a.lod)==lod_record['sha256']
    else:
        if not a.resource_manifest:ap.error('--resource-manifest or --storage-proof is required')
        records=load(a.resource_manifest)['files'];expected_bytes=932174840
    for entry in records:
        if not entry['path'].startswith(DATA):continue
        relative=entry['path'][len(DATA):];p=(resource_root/relative).resolve()
        assert p.is_relative_to(resource_root) and '..' not in Path(relative).parts
        assert p.is_file() and p.stat().st_size==entry['size'] and sha(p)==entry['sha256'],relative
        assert p.suffix.lower() in ('.p3m','.pak','.p3w','.p3v'),relative
        entries.append((p,entry['path']))
    assert len(entries)==247 and len({name.casefold() for _,name in entries})==247
    assert sum(p.stat().st_size for p,_ in entries)==expected_bytes
    entries.sort(key=lambda x:x[1].casefold())
    assert sha(a.lod)=='7dc4880c842a3b88b8fd9cbe3e28247421b876611626aa901b33972bcf13a024'
    assets=[]
    for kind,members in [('program',[(a.bda,'应用/程序/仙剑3.bda')]),('resources',entries),('actor-lod',[(a.lod,DATA+'PAL3LOD.PAK')])]:
        path=out/f'BBKH1-pal3-v{version}-{kind}.zip';item=archive(path,members);assets.append(item)
        print(json.dumps(dict(prepared=path.name,bytes=item['bytes'])),flush=True)
    shutil.copyfile(a.bda,out/'H1PAL3.bda')
    assets.append(dict(name='H1PAL3.bda',bytes=a.bda.stat().st_size,sha256=bda_sha))
    install=(ROOT/'docs/INSTALL_A_B.md').read_text(encoding='utf-8')
    (out/'INSTALL-A-B.md').write_text(install,encoding='utf-8')
    assets.append(dict(name='INSTALL-A-B.md',bytes=(out/'INSTALL-A-B.md').stat().st_size,sha256=sha(out/'INSTALL-A-B.md')))
    meta=dict(version=version,asset_type='runtime',source_commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),
        bda_sha256=bda_sha,includes_user_saves=False,
        includes_firmware=False,resources_bytes=expected_bytes,optional_lod_bytes=a.lod.stat().st_size,
        total_resources_bytes=expected_bytes+a.lod.stat().st_size,storage_proof_sha256=sha(a.storage_proof) if storage else None,
        resource_drive_priority=['B','A'],resource_path=DATA,assets=assets,
        validation=dict(native_save_and_title_load=True,ab_filesystem_model_cases=[c['label'] for c in drives['cases']],
                        hardware_ab_matrix=False,full_playthrough=False,
                        installed_files_sha256_verified=storage['resource_files'] if storage else 0,
                        new_movie_hardware_playback_tested=storage['runtime_tested'] if storage else False))
    (out/'runtime-manifest.json').write_text(json.dumps(meta,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    names=[x['name'] for x in assets]+['runtime-manifest.json']
    (out/'RUNTIME-SHA256SUMS.txt').write_text(''.join(sha(out/name)+'  '+name+'\n' for name in names),encoding='utf-8')
    print(json.dumps(dict(ok=True,assets=names+['RUNTIME-SHA256SUMS.txt'],bda_sha256=bda_sha)),flush=True)

if __name__=='__main__':main()
