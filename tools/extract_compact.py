"""Extract verified compact downloads on the PC using Python's standard library."""
import argparse,hashlib,json,lzma,os,shutil,tarfile
from pathlib import Path

PREFIX='应用/数据/游戏/PAL3/'

def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('archive',type=Path)
    ap.add_argument('--output',type=Path,required=True);ap.add_argument('--manifest',type=Path);a=ap.parse_args()
    manifest=a.manifest or a.archive.parent/'compact-manifest.json'
    report=json.loads(manifest.read_text(encoding='utf-8'))
    asset=next(x for x in report['archives'] if x['name']==a.archive.name)
    assert a.archive.stat().st_size==asset['bytes'] and sha(a.archive)==asset['sha256'],'Archive checksum mismatch'
    out=a.output.resolve();expected=asset['members'];targets={};seen=set()
    for name in expected:
        assert name.startswith(PREFIX) and '..' not in Path(name).parts
        target=(out/name).resolve();assert target.is_relative_to(out) and not target.exists(),name
        targets[name]=target
    out.mkdir(parents=True,exist_ok=True)
    with lzma.open(a.archive,'rb') as stream:
        with tarfile.open(fileobj=stream,mode='r|') as tar:
            for member in tar:
                assert member.isfile() and member.name in expected and member.name not in seen,member.name
                target=targets[member.name];target.parent.mkdir(parents=True,exist_ok=True)
                assert target.resolve().is_relative_to(out)
                with tar.extractfile(member) as src,target.open('xb') as dst:shutil.copyfileobj(src,dst)
                assert target.stat().st_size==expected[member.name]['size'] and sha(target)==expected[member.name]['sha256'],member.name
                os.utime(target,(member.mtime,member.mtime));seen.add(member.name)
        while stream.read(1024*1024):pass
    assert seen==set(expected)
    print(json.dumps(dict(ok=True,files=len(seen),all_sha256_match=True,output=str(out)),ensure_ascii=False))

if __name__=='__main__':main()
