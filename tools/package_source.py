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
    (out/'RELEASE_NOTES.md').write_text('仙剑3 H1 引擎源码预览 '+version+'\n\n仅包含已审计源码、转换工具与验证说明。原版游戏素材、私有生成文件、固件、存档和完整 BDA 均不在此发布物中。完整私有构建与运行方法见 README。15 FPS 目标及自然全流程通关尚未完成。\n',encoding='utf-8')
    print(json.dumps(meta))
if __name__=='__main__':main()
