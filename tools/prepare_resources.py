#!/usr/bin/env python3
"""Incrementally rebuild the owner's PAL3 resources for the H1 port.

The backup and retail install are read only. Every generated file is written
below --output, and provenance/validation reports go to --reports.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys
import time

PROJECT = Path(__file__).resolve().parents[1]
LEGACY = Path(__file__).resolve().parent / 'legacy_assets'
sys.path.insert(0, str(LEGACY))


def sha(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def write_json(path: Path, value: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


def seed(backup: Path, output: Path, reports: Path) -> None:
    if backup.resolve() == output.resolve() or backup.resolve() in output.resolve().parents:
        raise ValueError('Output must be separate from the preserved backup')
    if not (backup / 'manifest.p3m').is_file():
        raise FileNotFoundError(f'Backup manifest missing: {backup}')
    copied = 0
    for source in backup.rglob('*'):
        if source.is_file():
            target = output / source.relative_to(backup)
            if not target.exists():
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source, target)
                copied += 1
    write_json(reports / 'backup-provenance.json', {
        'backup': str(backup.resolve()), 'output': str(output.resolve()),
        'backup_manifest_sha256': sha(backup / 'manifest.p3m'),
        'backup_bundle_sha256': sha(backup / 'PAL3.PAK'), 'copied_files': copied,
    })
    print(f'Seeded {copied} missing files from the preserved backup', flush=True)


def modules():
    if not (LEGACY / 'pal3_convert.py').is_file():
        raise FileNotFoundError('Recovered pal3_convert.py is required; no resource format is guessed')
    import build_assets
    return build_assets


def restore_mainrole_preloads(output: Path) -> None:
    b = modules()
    manifest_path = output / 'manifest.p3m'
    pack = b.parse_pack(b.decode_storage_blob(manifest_path.read_bytes()), b.MAGIC_MANIFEST)
    entries = pack.section(b.SectionType.MANIFEST_ENTRIES)
    strings = pack.section(b.SectionType.STRINGS)
    records = bytearray(entries.data)
    wanted = {(101, 'C02'), (101, 'C03'), (104, 'C02'), (104, 'C03')}
    found = set()
    changed = 0
    for index in range(entries.count):
        record = list(b.MANIFEST_ENTRY.unpack_from(records, index * entries.stride))
        action = bytes(strings.data[record[6]:record[6] + record[7]]).decode('ascii').upper()
        key = (record[5], action)
        if record[0] == b.ENTRY_ACTOR and key in wanted:
            found.add(key)
            if not record[8] & b.ACTOR_FLAG_PRELOAD:
                record[8] |= b.ACTOR_FLAG_PRELOAD
                b.MANIFEST_ENTRY.pack_into(records, index * entries.stride, *record)
                changed += 1
    if found != wanted:
        raise ValueError(f'Missing main-role movement preloads: {wanted - found}')
    if changed:
        info = bytes(pack.section(b.SectionType.MANIFEST_INFO).data)
        digest = hashlib.sha256(info + records + strings.data).digest()
        sections = [b.SectionPayload(section.type,
                    bytes(records) if section.type == b.SectionType.MANIFEST_ENTRIES else bytes(section.data),
                    count=section.count, stride=section.stride, flags=section.flags)
                    for section in pack.sections]
        result = b.build_pack(b.MAGIC_MANIFEST, sections, digest, flags=pack.flags)
        b.write_atomic(manifest_path, b.encode_storage_blob(result))
        print(f'Restored {changed} main-role movement preloads from the P197 policy', flush=True)


def complete_actors(install: Path, decoder, output: Path, reports: Path) -> None:
    b = modules()
    b.build_incremental_movement_actor_assets(install, decoder, output)
    b.build_incremental_combat_actor_assets(install, decoder, output)
    b.refresh_actor_requirement_report(install, decoder, output, reports)
    archive = b.CpkArchive(install / 'basedata' / 'basedata.cpk', decoder)
    packed_keys = {(actor, action.upper()) for actor, action, *_ in
                   b.decode_manifest_actor_entries((output / 'manifest.p3m').read_bytes())}
    discovered = set()
    for scene_name, subscenes in b.SCENE_SUBSCENES.items():
        scene_archive = b.CpkArchive(install / 'scene' / f'{scene_name}.cpk', decoder)
        program = b.decode_sce(b.read_sce(scene_archive.read(scene_name.lower() + '.sce')))
        for subscene in subscenes:
            scene = b.read_scn(scene_archive.read(subscene + '.scn'))
            discovered.update(b.scene_actor_requirements(scene))
            discovered.update(b.scene_script_actor_requirements(scene, program))
    requirements = [key for key in sorted(discovered)
                    if (b.actor_runtime_id(key[0]), key[1].upper()) not in packed_keys
                    and b.actor_clip_source_available(archive.entries, *key)]
    added = []
    for role, action in requirements:
        digest = hashlib.sha256()
        source = f'role/{role}/{action}.mv3'
        if source.casefold() in archive.entries:
            frames, triangles, textures, duration = b.build_role_from_path(
                archive, digest, source, b.ACTOR_TEXTURE_OVERRIDES.get(role.casefold()))
        else:
            frames, triangles, textures, duration = b.build_role_from_legacy_path(
                archive, digest, role, action)
        packed = b.encode_actor_pack(frames, triangles, textures, digest.digest(), duration)
        b.parse_pack(packed)
        entry = b.ManifestInput(b.ENTRY_ACTOR, f'role/{role}_{action}.p3a', packed,
                               actor_id=b.actor_runtime_id(role), action=action,
                               actor_vertex_count=len(frames[0]))
        added.append(entry)
        print(f'Converted required actor {role}/{action}', flush=True)
    if added:
        manifest = b.upsert_manifest_entries((output / 'manifest.p3m').read_bytes(), added)
        for entry in added:
            b.write_atomic(output / entry.relative_path, b.encode_storage_blob(entry.data))
        b.write_atomic(output / 'manifest.p3m', manifest)
    # Action coverage alone misses SetRoleTexture's independent actor clips.
    # In particular Q05/1002 requests 109_B before restoring the neutral skin.
    from build_story_textures import Resources, audit, build as build_textures
    import tempfile
    manifest = (output / 'manifest.p3m').read_bytes()
    if audit(manifest, Resources(output))['missing']:
        with tempfile.TemporaryDirectory(prefix='story-textures-', dir=reports) as tmp:
            patch = Path(tmp)
            result = build_textures(install, output, patch)
            for file in sorted(patch.rglob('*')):
                if file.is_file() and file.name != 'manifest.p3m':
                    b.write_atomic(output / file.relative_to(patch), file.read_bytes())
            b.write_atomic(output / 'manifest.p3m', (patch / 'manifest.p3m').read_bytes())
            write_json(reports / 'story-textures.json', result)
    b.refresh_actor_preload_policy(output)
    restore_mainrole_preloads(output)
    b.refresh_actor_requirement_report(install, decoder, output, reports)
    write_json(reports / 'added-actors.json', {
        'added': [entry.relative_path for entry in added],
        'total_actors': len(b.decode_manifest_actor_entries((output / 'manifest.p3m').read_bytes())),
    })


def coverage(install: Path, decoder, reports: Path) -> None:
    b = modules()
    for name in [*b.SCENE_SUBSCENES, 'BIGMAP']:
        if name == 'BIGMAP':
            archive = b.CpkArchive(install / 'basedata' / 'basedata.cpk', decoder)
            source_path = 'ui/bigmap/bigmap.sce'
            source_name = 'basedata.cpk:' + source_path
        else:
            archive = b.CpkArchive(install / 'scene' / f'{name}.cpk', decoder)
            source_path = name.lower() + '.sce'
            source_name = f'scene/{name}.cpk:{source_path}'
        raw = archive.read(source_path)
        program = b.apply_script_scene_aliases(name, b.decode_sce(b.read_sce(raw)))
        b.write_coverage_report(reports / f'{name}-sce-coverage.json',
                               b.build_coverage_report(program, source_name=source_name,
                                                       source_sha256=hashlib.sha256(raw).hexdigest()))


def write_resource_summary(output: Path, reports: Path) -> None:
    from collections import Counter
    from pack_movie import MOVIE_HEADER, MAGIC_MOVIE
    movies = []
    dimensions = Counter()
    for path in sorted((output / 'movie').glob('*.p3v')):
        with path.open('rb') as source:
            header = MOVIE_HEADER.unpack(source.read(MOVIE_HEADER.size))
        if header[0] != MAGIC_MOVIE or header[2] != MOVIE_HEADER.size:
            raise ValueError(f'Invalid movie header in resource summary: {path}')
        width, height, frames = header[3], header[4], header[7]
        dimensions[f'{width}x{height}'] += 1
        movies.append({'name': path.stem, 'width': width, 'height': height,
                       'frames': frames, 'bytes': path.stat().st_size})
    write_json(reports / 'resource-summary.json', {
        'resource_root': str(output.resolve()),
        'manifest_bytes': (output / 'manifest.p3m').stat().st_size,
        'manifest_sha256': sha(output / 'manifest.p3m'),
        'bundle_bytes': (output / 'PAL3.PAK').stat().st_size,
        'bundle_sha256': sha(output / 'PAL3.PAK'),
        'movie_count': len(movies), 'movie_dimensions': dict(dimensions),
        'movie_bytes': sum(movie['bytes'] for movie in movies), 'movies': movies,
    })


def audit_bundle(output: Path, reports: Path) -> None:
    import pack_asset_bundle
    bundle_path = output / 'PAL3.PAK'
    data = bundle_path.read_bytes()
    records = {record[0]: record[1:] for record in pack_asset_bundle.parse_asset_bundle(data)}
    listed = set()
    for line in (output / 'PAL3.PAK.LST').read_text(encoding='utf-8').splitlines():
        path, size, digest = line.split('\t')
        key = pack_asset_bundle.bundle_path_hash(path)
        if key in listed or key not in records:
            raise ValueError(f'Bundle list has duplicate or missing member: {path}')
        listed.add(key)
        offset, length = records[key]
        if length != int(size) or hashlib.sha256(data[offset:offset+length]).hexdigest() != digest:
            raise ValueError(f'Bundle content mismatch: {path}')
    if listed != set(records):
        raise ValueError('Bundle contains members absent from its list')
    write_json(reports / 'bundle-integrity.json', {
        'status': 'clean', 'member_count': len(records), 'size_bytes': len(data),
        'bundle_sha256': hashlib.sha256(data).hexdigest(),
        'list_sha256': sha(output / 'PAL3.PAK.LST'),
        'manifest_sha256': sha(output / 'manifest.p3m'),
    })
    write_resource_summary(output, reports)


def audit(install: Path, decoder, output: Path, reports: Path,
          storage_policy: Path | None = None) -> None:
    b = modules()
    restore_mainrole_preloads(output)
    import pack_asset_bundle
    import audit_source_coverage
    import audit_completeness
    bundle, members = pack_asset_bundle.build_asset_bundle(output,
        storage_policy=storage_policy.read_bytes() if storage_policy else None)
    (output / 'PAL3.PAK').write_bytes(bundle)
    (output / 'PAL3.PAK.LST').write_text(''.join(
        f'{member.relative_path}\t{member.size}\t{member.sha256}\n'
        for member in sorted(members, key=lambda member: member.relative_path)), encoding='utf-8')
    audit_bundle(output, reports)
    coverage(install, decoder, reports)
    b.refresh_actor_requirement_report(install, decoder, output, reports)
    source_report = audit_source_coverage.build_report(install, decoder, output, reports,
        derived_report_root=PROJECT / 'build/reports')
    audit_source_coverage.write_report(source_report, reports)
    complete_report = audit_completeness.build_report(output, reports)
    write_json(reports / 'pal3-completeness.json', complete_report)
    (reports / 'pal3-completeness.txt').write_text(
        audit_completeness.render_text_report(complete_report), encoding='utf-8')
    print(json.dumps({'source': source_report['status'], 'completeness': complete_report['status'],
                      'source_summary': source_report['summary'],
                      'completeness_summary': complete_report['summary']}, ensure_ascii=False, indent=2))
    if source_report['status'] != 'clean' or complete_report['status'] != 'clean':
        raise RuntimeError('Resource verification found issues; consult the saved reports')


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--install', type=Path, required=True)
    parser.add_argument('--backup', type=Path)
    parser.add_argument('--output', type=Path, default=PROJECT / 'build/resources/PAL3')
    parser.add_argument('--reports', type=Path, default=PROJECT / 'build/reports/resources')
    parser.add_argument('--lzo', type=Path)
    parser.add_argument('--ffmpeg', type=Path)
    parser.add_argument('--bundle-storage-policy', type=Path,
                        help='Previous deployed PAK whose per-member expansion policy is retained')
    parser.add_argument('--phase', choices=('seed', 'actors', 'movies', 'scenes', 'audit', 'all'), default='all')
    args = parser.parse_args()
    args.output = args.output.resolve()
    args.reports = args.reports.resolve()
    if args.output == args.install.resolve() or args.install.resolve() in args.output.parents:
        parser.error('Output must be outside the original retail installation')
    args.reports.mkdir(parents=True, exist_ok=True)
    if args.phase in ('seed', 'all'):
        if args.backup is None:
            parser.error('--backup is required for seed/all')
        seed(args.backup, args.output, args.reports)
    if args.phase == 'seed':
        return
    b = modules()
    install = b.locate_install(args.install)
    decoder = b.LzoDecoder(b.locate_lzo(args.lzo))
    if args.phase in ('scenes', 'all'):
        from refresh_scene_progress import refresh
        refresh(install, args.output, args.reports / 'scene-progress.json', decoder)
    if args.phase in ('actors', 'all'):
        complete_actors(install, decoder, args.output, args.reports)
    if args.phase in ('movies', 'all'):
        import pack_movie
        from native_movie_codec import enable
        enable(pack_movie, PROJECT / 'build/host-tools')
        ffmpeg = args.ffmpeg
        if ffmpeg is None:
            import imageio_ffmpeg
            ffmpeg = Path(imageio_ffmpeg.get_ffmpeg_exe())
        original_pack = b.pack_named_bink_movie
        def monitored_pack(source, name, ffmpeg_path=None):
            started = time.perf_counter()
            print(f'Converting movie {name}', flush=True)
            result = original_pack(source, name, ffmpeg_path)
            print(f'Movie {name}: {result.frame_count} frames in {time.perf_counter() - started:.1f}s', flush=True)
            return result
        b.pack_named_bink_movie = monitored_pack
        b.build_incremental_opening_assets(install, decoder, args.output, ffmpeg)
        b.build_incremental_movie_assets(install, decoder, args.output, ffmpeg)
    if args.phase in ('audit', 'all'):
        audit(install, decoder, args.output, args.reports, args.bundle_storage_policy)
    write_json(args.reports / 'resource-provenance.json', {
        'retail_install': str(install), 'phase': args.phase, 'resource_root': str(args.output),
        'manifest_sha256': sha(args.output / 'manifest.p3m'),
        'basedata_sha256': sha(install / 'basedata/basedata.cpk'),
        'movie_sha256': sha(install / 'movie/movie.cpk'),
        'movie_end_sha256': sha(install / 'movie/movie_end.cpk'),
        'local_only': True,
    })


if __name__ == '__main__':
    main()
