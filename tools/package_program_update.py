"""Package a verified full BDA update without duplicating unchanged resources."""
from pathlib import Path
import argparse,hashlib,json,shutil,subprocess,zipfile
ROOT=Path(__file__).resolve().parents[1]

def sha(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--bda',type=Path,required=True)
    p.add_argument('--output-dir',type=Path)
    p.add_argument('--resources-tag',default='v0.1.0-alpha.2')
    a=p.parse_args();version=(ROOT/'VERSION').read_text(encoding='utf-8').strip()
    if subprocess.check_output(['git','status','--porcelain','--untracked-files=no'],cwd=ROOT,text=True).strip():
        p.error('Commit the source before packaging its release')
    meta=json.loads(a.bda.with_suffix('.build.json').read_text(encoding='utf-8'))
    lock=json.loads((ROOT/'sdk.lock.json').read_text(encoding='utf-8'))
    if meta['asset_mode']!='private-retail-ui' or meta['sdk_commit']!=lock['commit'] or sha(a.bda)!=meta['sha256']:
        p.error('Expected an intact full retail-art BDA built with the pinned SDK')
    for name,digest in {**meta['sources'],**meta['headers']}.items():
        if sha(ROOT/name)!=digest:p.error('Rebuild after input changes: '+name)
    out=a.output_dir or ROOT/'build'/('program-release-v'+version);out.mkdir(parents=True,exist_ok=True)
    bda=out/'H1PAL3.bda';shutil.copyfile(a.bda,bda)
    archive=out/f'BBKH1-pal3-v{version}-program.zip'
    with zipfile.ZipFile(archive,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        entry=zipfile.ZipInfo('应用/程序/仙剑3.bda',date_time=(2026,10,28,0,0,0))
        entry.external_attr=0o100644<<16;entry.compress_type=zipfile.ZIP_DEFLATED
        z.writestr(entry,bda.read_bytes(),compresslevel=9)
    with zipfile.ZipFile(archive) as z:
        assert z.namelist()==['应用/程序/仙剑3.bda']
        assert hashlib.sha256(z.read(z.namelist()[0])).hexdigest()==meta['sha256']
    install=out/'INSTALL-A-B.md';shutil.copyfile(ROOT/'docs/INSTALL_A_B.md',install)
    manifest=out/'program-manifest.json'
    result=dict(version=version,source_commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),
                sdk_commit=lock['commit'],bda_sha256=meta['sha256'],bda_bytes=bda.stat().st_size,
                program_zip=archive.name,program_zip_sha256=sha(archive),
                resources_release=a.resources_tag,resources_changed=False,includes_user_saves=False)
    manifest.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    files=(bda,archive,install,manifest)
    (out/'PROGRAM-SHA256SUMS.txt').write_text(''.join(sha(x)+'  '+x.name+'\n' for x in files),encoding='utf-8')
    print(json.dumps(result,ensure_ascii=False),flush=True)

if __name__=='__main__':main()
