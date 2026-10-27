"""Share byte-identical generated resource inputs without removing any paths.

Both resource trees remain readable with identical content. Files that differ
are left alone. The source is never written; only verified duplicate generated
files in the destination are replaced by hard links on the same volume.
"""
from pathlib import Path
import argparse
import hashlib
import os


def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').digest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--destination', type=Path, required=True)
    parser.add_argument('--streams-only', action='store_true', help='Share only unchanged generated audio/video files')
    args = parser.parse_args()
    project = Path(__file__).resolve().parents[1]
    source, destination = args.source.resolve(), args.destination.resolve()
    assert source.is_relative_to(project/'build') and destination.is_relative_to(project/'build')
    assert source != destination and source.is_dir() and destination.is_dir()
    shared = saved = 0
    different = []
    for target in destination.rglob('*'):
        if not target.is_file() or target.name in ('manifest.p3m', 'PAL3.PAK', 'PAL3.PAK.LST'):
            continue
        if args.streams_only and target.suffix.lower() not in ('.p3w', '.p3v'):
            continue
        original = source/target.relative_to(destination)
        if not original.is_file() or os.path.samefile(original, target):
            continue
        if target.stat().st_size != original.stat().st_size or digest(target) != digest(original):
            different.append(str(target.relative_to(destination)))
            continue
        temporary = target.with_name(target.name + '.verified-link')
        assert not temporary.exists()
        os.link(original, temporary)
        # Atomic replacement preserves a valid complete file even if interrupted.
        os.replace(temporary, target)
        assert os.path.samefile(original, target)
        shared += 1
        saved += original.stat().st_size
    print(dict(shared_files=shared, shared_logical_bytes=saved, differing_files_unchanged=different))


if __name__ == '__main__':
    main()
