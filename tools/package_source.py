"""Package only audited tracked source; never package a retail/fixture BDA."""
import hashlib,json,subprocess,zipfile
from pathlib import Path
from audit_source import ROOT,audit
def main():
    if subprocess.check_output(['git','status','--porcelain','--untracked-files=no'],cwd=ROOT,text=True).strip():
        raise RuntimeError('Commit tracked source changes before packaging; the manifest must describe that exact commit')
    files=audit();version=(ROOT/'VERSION').read_text().strip();out=ROOT/'dist';out.mkdir(exist_ok=True)
    name=f'BBKH1-pal3-v{version}-source-only.zip';archive=out/name
    with zipfile.ZipFile(archive,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for p in files:
            entry=zipfile.ZipInfo(f'BBKH1-pal3/{p}',date_time=(2026,10,27,0,0,0));entry.external_attr=0o100644<<16;entry.compress_type=zipfile.ZIP_DEFLATED
            z.writestr(entry,(ROOT/p).read_bytes())
    digest=hashlib.sha256(archive.read_bytes()).hexdigest()
    meta=dict(version=version,source_commit=subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),
              sdk_commit=json.loads((ROOT/'sdk.lock.json').read_text())['commit'],source_archive=name,sha256=digest,
              bytes=archive.stat().st_size,files=len(files),game_data_included=False,bda_included=False)
    (out/'source-manifest.json').write_text(json.dumps(meta,indent=2)+'\n')
    sums=[]
    for p in (archive,out/'source-manifest.json'):sums.append(hashlib.sha256(p.read_bytes()).hexdigest()+'  '+p.name)
    (out/'SHA256SUMS.txt').write_text('\n'.join(sums)+'\n')
    notes=(ROOT/'RELEASE_NOTES.md').read_bytes()
    assert ('v'+version) in notes.decode('utf-8').splitlines()[0], 'Release notes version mismatch'
    (out/'RELEASE_NOTES.md').write_bytes(notes)
    print(json.dumps(meta))
if __name__=='__main__':main()
