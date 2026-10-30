"""Build or verify the archived visibility experiment without editing production sources.

This experiment did not improve physical H1 frame rates. It stays outside the
release profile; this helper never deploys a program or updates dist/.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise RuntimeError(f"Experimental insertion point changed: {old}")
    return text.replace(old, new)


def prepare_renderer(directory):
    directory.mkdir(parents=True, exist_ok=True)
    renderer = replace_once((ROOT / 'src/renderer.c').read_text(encoding='utf-8'),
                            '"pal3_map_cache.inc"', '"map_cache_experiment.inc"')
    cache = replace_once((ROOT / 'include/pal3_map_cache.inc').read_text(encoding='utf-8'),
                         '"pal3_sector_bvh.inc"', '"visibility_bvh_experiment.inc"')
    cache = replace_once(cache, 'pal3_memory_free(g->sector_bvh);',
                         'pal3_sector_bvh_destroy(g->sector_bvh);')
    (directory / 'renderer.c').write_text(renderer, encoding='utf-8', newline='\n')
    (directory / 'map_cache_experiment.inc').write_text(cache, encoding='utf-8', newline='\n')
    for name in ('visibility_bvh_experiment.inc', 'visibility_cells_runtime.inc'):
        shutil.copyfile(ROOT / 'platform/tests' / name, directory / name)
    return directory / 'renderer.c'


def test(args):
    sys.path.insert(0, str(ROOT / 'tools/legacy_assets'))
    from pack_asset_bundle import parse_asset_bundle, bundle_path_hash
    from pal3_storage import decode_storage_blob

    output = args.output_dir.resolve()
    renderer = prepare_renderer(output / 'source')
    compiler = shutil.which(str(args.cc))
    if not compiler:
        raise RuntimeError(f'Host C compiler not found: {args.cc}')
    env = os.environ.copy()
    env['PATH'] = str(Path(compiler).parent) + os.pathsep + env['PATH']
    executable = output / ('visibility-test.exe' if os.name == 'nt' else 'visibility-test')
    command = [compiler, '-std=gnu11', '-O2', '-flto', '-ffunction-sections',
               '-fdata-sections', '-DH1PAL3_NATIVE=1', '-Wno-pointer-to-int-cast',
               '-DPAL3_VISIBILITY_TEST_RENDERER="' + renderer.as_posix() + '"',
               '-I', str(ROOT / 'include'), '-I', str(ROOT / 'platform'),
               str(ROOT / 'src/memory.c'), str(ROOT / 'tests/visibility_cells_test.c'),
               '-Wl,--gc-sections', '-o', str(executable)]
    subprocess.run(command, check=True, env=env)
    raw = (args.resources / 'PAL3.PAK').read_bytes()
    index = {key: (offset, size) for key, offset, size in parse_asset_bundle(raw)}
    manifest = args.visibility_root.parent / 'visibility-build.json'
    records = []
    for record in json.loads(manifest.read_text(encoding='utf-8'))['records']:
        name = record['scene']
        offset, size = index[bundle_path_hash('scene/' + name + '.p3s')]
        scene = output / (name + '.p3s')
        scene.write_bytes(decode_storage_blob(raw[offset:offset + size]))
        visibility = output / (name + '.p3i')
        visibility.write_bytes(decode_storage_blob((args.visibility_root / record['file']).read_bytes()))
        result = subprocess.run([str(executable), str(scene), str(visibility)],
                                capture_output=True, text=True, env=env)
        row = dict(scene=name, ok=result.returncode == 0, output=result.stdout + result.stderr)
        records.append(row)
        print(json.dumps(row, ensure_ascii=False), flush=True)
    report = dict(ok=all(row['ok'] for row in records) and bool(records), records=records)
    (output / 'verification.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    if not report['ok']:
        raise RuntimeError('Visibility mask comparison failed; see verification.json')


def build(args):
    renderer = prepare_renderer(args.output_dir.resolve() / 'source')
    command = [sys.executable, str(ROOT / 'tools/build.py'), '--source-dir', str(renderer.parent),
               '--output-dir', str(args.output_dir.resolve()), '--no-dist']
    sources = sorted(path for path in (ROOT / 'src').rglob('*.c')
                     if 'runtime' not in path.relative_to(ROOT / 'src').parts
                     and path.name != 'platform_bbk.c')
    for path in sources:
        if path == ROOT / 'src/renderer.c':
            path = renderer
        command += ['--source', str(path)]
    defines = json.loads((ROOT / 'build-profile.json').read_text(encoding='utf-8'))['defines']
    for define in [*defines, 'PAL3_PRECOMPUTED_VISIBILITY=1']:
        command += ['--define', define]
    for name in ('toolchain', 'sdk', 'private_ui', 'icon'):
        if value := getattr(args, name):
            command += ['--' + name.replace('_', '-'), str(value)]
    if args.ci_fixtures:
        command += ['--ci-fixtures']
    subprocess.run(command, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='mode', required=True)
    host = sub.add_parser('test', help='Compare 20,000 camera masks per generated scene')
    host.add_argument('--resources', type=Path, required=True)
    host.add_argument('--visibility-root', type=Path, required=True)
    host.add_argument('--cc', default=os.environ.get('CC', 'gcc'))
    host.add_argument('--output-dir', type=Path, default=ROOT / 'build/visibility-cells/host-test')
    host.set_defaults(run=test)
    native = sub.add_parser('build', help='Build an experimental complete BDA; never deploy it')
    native.add_argument('--output-dir', type=Path, default=ROOT / 'build/visibility-cells/experiment')
    for name in ('toolchain', 'sdk', 'private-ui', 'icon'):
        native.add_argument('--' + name, type=Path)
    native.add_argument('--ci-fixtures', action='store_true')
    native.set_defaults(run=build)
    args = parser.parse_args()
    args.run(args)


if __name__ == '__main__':
    main()
