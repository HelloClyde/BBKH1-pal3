"""Lossless PC-side XZ downloads; the installed runtime files stay identical."""
import argparse,hashlib,json,lzma,tarfile,time
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
PREFIX='应用/数据/游戏/PAL3/'

def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()

def package(path,entries,dictionary_mib):
    started=time.monotonic()
    filters=[dict(id=lzma.FILTER_LZMA2,preset=6,dict_size=dictionary_mib*1024*1024)]
    with lzma.open(path,'wb',format=lzma.FORMAT_XZ,filters=filters) as stream:
        with tarfile.open(fileobj=stream,mode='w|',format=tarfile.PAX_FORMAT) as tar:
            for name,(source,expected) in entries.items():
                assert source.stat().st_size==expected['size'],name
                info=tarfile.TarInfo(name);info.size=expected['size'];info.mtime=1793059200;info.mode=0o644
                with source.open('rb') as f:tar.addfile(info,f)
    compression_seconds=time.monotonic()-started;seen=set()
    with lzma.open(path,'rb') as stream:
        with tarfile.open(fileobj=stream,mode='r|') as tar:
            for info in tar:
                assert info.isfile() and info.name in entries and info.name not in seen,info.name
                assert info.name.startswith(PREFIX) and '..' not in Path(info.name).parts
                expected=entries[info.name][1]
                with tar.extractfile(info) as f:assert hashlib.file_digest(f,'sha256').hexdigest()==expected['sha256'],info.name
                assert info.size==expected['size'];seen.add(info.name)
        while stream.read(1024*1024):pass  # consume and validate the XZ footer
    assert seen==set(entries)
    return dict(name=path.name,bytes=path.stat().st_size,sha256=sha(path),files=len(seen),
        installed_bytes=sum(x[1]['size'] for x in entries.values()),all_extracted_sha256_match=True,
        compression_seconds=round(compression_seconds,2),total_seconds=round(time.monotonic()-started,2))

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--resources',type=Path,required=True)
    ap.add_argument('--lod',type=Path,required=True);ap.add_argument('--runtime-manifest',type=Path,required=True)
    ap.add_argument('--output-dir',type=Path,default=ROOT/'build/compact-download')
    ap.add_argument('--dictionary-mib',type=int,choices=(8,32,64,128),default=64);a=ap.parse_args()
    out=a.output_dir.resolve()
    if not out.is_relative_to((ROOT/'build').resolve()):raise ValueError('Keep private archives under ignored build/')
    out.mkdir(parents=True,exist_ok=True);m=json.loads(a.runtime_manifest.read_text(encoding='utf-8'));results=[]
    for kind in ('resources','actor-lod'):
        asset=next(x for x in m['assets'] if x['name'].endswith('-'+kind+'.zip'));entries={}
        for name,expected in asset['members'].items():
            assert name.startswith(PREFIX) and '..' not in Path(name).parts
            source=a.resources/name[len(PREFIX):] if kind=='resources' else a.lod
            entries[name]=(source,expected)
        target=out/asset['name'].replace('.zip','.tar.xz')
        print(json.dumps(dict(compressing=target.name,installed_files=len(entries))),flush=True)
        result=package(target,entries,a.dictionary_mib);result.update(zip_bytes=asset['bytes'],saved_bytes=asset['bytes']-target.stat().st_size)
        result['members']={name:expected for name,(_,expected) in entries.items()}
        results.append(result);print(json.dumps({k:v for k,v in result.items() if k!='members'}),flush=True)
    report=dict(codec='XZ / LZMA2 preset 6; decompressed on PC',dictionary_mib=a.dictionary_mib,runtime_modified=False,
        bda_sha256=m['bda_sha256'],all_installed_files_byte_identical=True,archives=results,
        zip_total_bytes=sum(x['zip_bytes'] for x in results),compact_total_bytes=sum(x['bytes'] for x in results))
    (out/'compact-manifest.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    paths=[out/x['name'] for x in results]+[out/'compact-manifest.json']
    (out/'COMPACT-SHA256SUMS.txt').write_text(''.join(sha(p)+'  '+p.name+'\n' for p in paths),encoding='utf-8')
    print(json.dumps(dict(ok=True,zip_bytes=report['zip_total_bytes'],compact_bytes=report['compact_total_bytes'])),flush=True)

if __name__=='__main__':main()
