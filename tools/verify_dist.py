"""Verify the explicit source-only release assets before any upload."""
import hashlib,json,zipfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def main():
    out=ROOT/'dist';m=json.loads((out/'source-manifest.json').read_text());expected={m['source_archive'],'source-manifest.json','SHA256SUMS.txt','RELEASE_NOTES.md'}
    actual={p.name for p in out.iterdir() if p.is_file()}
    if actual!=expected:raise ValueError('Unexpected/missing release assets: '+repr(actual^expected))
    archive=out/m['source_archive']
    if Path(m['source_archive']).name!=m['source_archive'] or not m['source_archive'].endswith('-source-only.zip'):
        raise ValueError('Unexpected source archive name')
    if archive.stat().st_size!=m['bytes'] or hashlib.sha256(archive.read_bytes()).hexdigest()!=m['sha256']:
        raise ValueError('Source manifest does not match archive')
    checked=set()
    for line in (out/'SHA256SUMS.txt').read_text().splitlines():
        digest,name=line.split('  ',1)
        if Path(name).name!=name or hashlib.sha256((out/name).read_bytes()).hexdigest()!=digest:raise ValueError('Release hash mismatch')
        if name in checked:raise ValueError('Duplicate checksum entry')
        checked.add(name)
    if checked!={m['source_archive'],'source-manifest.json'}:raise ValueError('Incomplete checksum list')
    with zipfile.ZipFile(archive) as z:
        if len(z.namelist())!=m['files'] or len(set(z.namelist()))!=m['files']:raise ValueError('Source file count mismatch')
        for p in z.namelist():
            q=Path(p)
            if not p.startswith('BBKH1-pal3/') or '..' in q.parts or q.parts[1] in ('private','build','dist','.tools','sdk') or q.suffix.lower() in ('.bda','.cpk','.pak','.dat','.dll','.exe','.nand','.iso'):
                raise ValueError('Forbidden source archive member '+p)
    if m['bda_included'] or m['game_data_included']:raise ValueError('Not a source-only release')
    print('Source-only release assets and SHA-256 verified.')
if __name__=='__main__':main()
