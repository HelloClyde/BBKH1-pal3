"""Install the pinned Windows cross compiler; never bundle it in releases."""
import argparse,hashlib,json,os,shutil,subprocess,tempfile,urllib.request,zipfile
from pathlib import Path,PurePosixPath
ROOT=Path(__file__).resolve().parents[1]
def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--archive',type=Path);a=ap.parse_args()
    if os.name!='nt':raise SystemExit('Pinned binary tools target Windows; set H1_GNU_BIN for an equivalent native compiler.')
    lock=json.loads((ROOT/'sdk.lock.json').read_text());base=ROOT/'.tools';base.mkdir(exist_ok=True)
    archive=a.archive or base/'mips-gcc-15.2.0.zip'
    if not archive.exists():
        if a.archive:raise FileNotFoundError(archive)
        request=urllib.request.Request(lock['toolchain_url'],headers={'User-Agent':'BBKH1-pal3 source build'})
        temporary=archive.with_suffix('.download')
        with urllib.request.urlopen(request,timeout=60) as src,temporary.open('wb') as dst:shutil.copyfileobj(src,dst)
        if hashlib.sha256(temporary.read_bytes()).hexdigest()!=lock['toolchain_archive_sha256']:raise ValueError('Untrusted toolchain download')
        temporary.replace(archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest()!=lock['toolchain_archive_sha256']:raise ValueError('Toolchain archive checksum mismatch')
    with tempfile.TemporaryDirectory(dir=base) as stage:
        with zipfile.ZipFile(archive) as z:
            for m in z.infolist():
                p=PurePosixPath(m.filename.replace('\\','/'))
                if p.is_absolute() or '..' in p.parts or ':' in m.filename or (m.external_attr>>16)&0o170000==0o120000:raise ValueError('Unsafe toolchain member')
            z.extractall(stage)
        compilers=list(Path(stage).rglob('bin/mipsel-none-elf-gcc.exe'))
        if len(compilers)!=1:raise ValueError('Unexpected compiler layout')
        text=subprocess.check_output([str(compilers[0]),'--version'],text=True)
        if '15.2.0' not in text:raise ValueError('Unexpected compiler version')
        shutil.copytree(compilers[0].parent.parent,base/'toolchain',dirs_exist_ok=True)
    print('Verified MIPS GCC 15.2.0 installed.')
if __name__=='__main__':main()
