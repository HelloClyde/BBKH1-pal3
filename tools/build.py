"""Build the native H1 PAL3 port, without any 9588 firmware ABI or SDK linkage."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import argparse
import re
import hashlib
import json
import os
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]

def run(command):
    result = subprocess.run(list(map(str, command)), capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    return result.stdout

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-dir', type=Path, default=ROOT / 'src')
    parser.add_argument('--sdk', type=Path, default=ROOT / 'sdk')
    parser.add_argument('--toolchain', type=Path, default=Path(os.environ.get('H1_GNU_BIN', ROOT / '.tools/toolchain/bin')))
    parser.add_argument('--output-dir', type=Path, default=ROOT / 'build/release')
    parser.add_argument('--icon', type=Path, default=ROOT / 'private/icon.png')
    parser.add_argument('--private-ui', type=Path, default=ROOT / 'private/generated')
    parser.add_argument('--ci-fixtures', action='store_true', help='Synthetic compile check only; not a playable release')
    parser.add_argument('--define', action='append', default=[])
    parser.add_argument('--source', type=Path, action='append', help='explicit engine source; repeat instead of automatic discovery')
    parser.add_argument('--no-dist', action='store_true')
    parser.add_argument('--tune', choices=('default','mips32','4kc','24kc'),
                        help='Compiler scheduling target; emitted ISA stays MIPS32 Release-1')
    args = parser.parse_args()
    profile = json.loads((ROOT/'build-profile.json').read_text())
    if not args.define:
        args.define = profile['defines']
    if args.tune is None:
        args.tune = profile.get('tune','default')
    if args.tune not in ('default','mips32','4kc','24kc'):
        parser.error('Unsupported compiler scheduling target in build profile')
    if args.ci_fixtures:
        from ci_ui_fixtures import prepare
        args.private_ui=prepare(ROOT/'build/ci-ui')
        args.icon=ROOT/'build/ci-ui/no-retail-icon.png'
        if not args.no_dist:parser.error('--ci-fixtures requires --no-dist')
    for name in ('pal3_menu_font.inc','pal3_title_cloud_art.inc','pal3_field_art.inc','pal3_ski_ui_art.inc','pal3_sword_flight_art.inc','pal3_game_ui_assets.inc','pal3_combat_ui_assets.inc','pal3_ui_monsters.inc'):
        if not (args.private_ui/name).is_file():parser.error('Missing private UI: run tools/generate_private_ui.py with your licensed install, or select --ci-fixtures --no-dist')
    source_dir, sdk, tc, build = (p.resolve() for p in (args.source_dir, args.sdk, args.toolchain, args.output_dir))
    sources = sorted(args.source or (p for p in source_dir.rglob('*.c') if 'runtime' not in p.relative_to(source_dir).parts and p.name != 'platform_bbk.c'))
    if not sources:
        parser.error(f'no recovered engine C sources in {source_dir}; supply --source-dir or --source')
    # Explicit scenario probes select top-level engine sources. Preserve the
    # streaming adapter's dependency in those builds as well as full releases.
    if any(p.name=='h264_runtime.c' for p in sources):
        selected={p.resolve() for p in sources}
        sources += [p for p in sorted((ROOT/'src/h264bsd').glob('*.c')) if p.resolve() not in selected]
    if not any(p.name == 'accel.c' for p in sources):
        sources.append(ROOT / 'src/accel.c')
    sources += sorted((ROOT / 'platform').glob('*.c'))
    sources += sorted((ROOT / 'platform').glob('*.S'))
    sources += [ROOT / 'src/runtime/entry.S', ROOT / 'src/runtime/startup.c']
    includes = [args.private_ui.resolve(), ROOT / 'platform', source_dir, source_dir.parent / 'include', ROOT / 'include', sdk / 'sdk/include']
    flags = ['-EL', '-march=mips32', '-mabi=32', '-msoft-float', '-mno-abicalls', '-G0', '-fno-pic',
             '-O2', '-g', '-std=gnu11', '-ffreestanding', '-fno-builtin', '-fno-stack-protector',
             '-ffunction-sections', '-fdata-sections', '-fno-strict-aliasing',
             '-DH1PAL3_NATIVE=1', f'-ffile-prefix-map={ROOT}=h1-pal3']
    flags += [f'-D{define}' for define in args.define]
    if args.tune != 'default':
        flags += ['-mtune='+args.tune]
    flags += [item for path in includes for item in ('-I', str(path))]
    build.mkdir(parents=True, exist_ok=True)
    header_files = sorted({p.resolve() for d in includes for pattern in ('*.h', '*.inc')
                           for p in d.rglob(pattern)})
    # Some rasterizer probes include its C file to exercise private kernels.
    # Include those transitive sources in caching, mutation guards and metadata.
    dependencies=set()
    def visit_includes(source):
        for name in re.findall(rb'^\s*#\s*include\s*"([^"]+\.c)"',source.read_bytes(),re.M):
            path=(source.parent/name.decode('utf-8')).resolve()
            if path.is_file() and path not in dependencies:
                dependencies.add(path);visit_includes(path)
    for source in sources:
        if source.suffix=='.c':visit_includes(source.resolve())
    source_inputs=list(dict.fromkeys([p.resolve() for p in sources]+sorted(dependencies)))
    input_hashes = {str(p.resolve()): hashlib.sha256(p.read_bytes()).hexdigest()
                    for p in [*source_inputs, *header_files]}
    headers = hashlib.sha256(b''.join(p.read_bytes() for p in [*header_files,*sorted(dependencies)])).digest()
    def compile_source(item):
        index, source = item
        source = source.resolve()
        obj = build / f'{index:03d}-{source.stem}.o'
        command = [tc / 'mipsel-none-elf-gcc.exe', *flags, '-c', source, '-o', obj]
        digest = hashlib.sha256(str(command).encode() + source.read_bytes() + headers).hexdigest()
        stamp = obj.with_suffix('.sha256')
        if not obj.exists() or not stamp.exists() or stamp.read_text() != digest:
            run(command)
            stamp.write_text(digest)
        return obj
    with ThreadPoolExecutor(max_workers=6) as pool:
        objects = list(pool.map(compile_source, enumerate(sources)))
    elf, raw, bda = (build / ('H1PAL3' + suffix) for suffix in ('.elf', '.bin', '.bda'))
    run([tc / 'mipsel-none-elf-gcc.exe', *flags, '-nostdlib', '-Wl,--gc-sections', '-Wl,--build-id=none',
         f'-Wl,-T,{ROOT / "src/runtime/h1.ld"}', f'-Wl,-Map,{build / "H1PAL3.map"}', '-o', elf, *objects, '-lgcc'])
    run([tc / 'mipsel-none-elf-objcopy.exe', '-O', 'binary', elf, raw])
    sys.path.insert(0, str(sdk))
    from h1_bda.header import HeaderFields, encode_header
    from h1_bda.resources import PAYLOAD_OFFSET, RESOURCE_OFFSET, RESOURCE_SIZES, build_icon_resources, build_diagnostic_resources
    from h1_bda.validate import validate_bda
    payload = raw.read_bytes()
    from validate_mxu_isa import validate as validate_mxu_isa
    mxu_isa = validate_mxu_isa(payload)
    if not mxu_isa['ok']:
        raise RuntimeError('JZ4740 MXU Release-1 validation failed: '+json.dumps(mxu_isa['rejected'][:4]))
    padding = (-(PAYLOAD_OFFSET + len(payload))) & 3
    fields = HeaderFields(category=0x47, file_size_minus_4=PAYLOAD_OFFSET + len(payload) + padding - 4,
                          payload_offset=PAYLOAD_OFFSET, resource_offset=RESOURCE_OFFSET, resource_sizes=RESOURCE_SIZES)
    # A generated neutral icon is an explicit SDK fallback until game artwork is supplied.
    resources = build_icon_resources(args.icon) if args.icon.exists() else build_diagnostic_resources()
    data = encode_header(fields, title='仙剑3', build_time='2026-10-23 00:00:00') + resources + payload + bytes(padding)
    bda.write_bytes(data)
    report = validate_bda(bda)
    if not report['ok']:
        raise RuntimeError(report)
    for name, expected in input_hashes.items():
        if hashlib.sha256(Path(name).read_bytes()).hexdigest() != expected:
            raise RuntimeError(f'Build input changed during compilation; rebuild after edits finish: {name}')
    symbols = {parts[2]: int(parts[0], 16) for line in run([tc / 'mipsel-none-elf-nm.exe', elf]).splitlines()
               if len(parts := line.split()) == 3}
    def public_path(p):
        try:return p.resolve().relative_to(ROOT).as_posix()
        except ValueError:return p.name
    meta = {'title': '仙剑3', 'platform': 'H1/Y100 V1.41', 'sha256': hashlib.sha256(data).hexdigest(),
            'size': len(data), 'hardware_verified': False, 'defines': args.define, 'symbols': symbols,
            'compiler_tune': args.tune,
            'asset_mode': 'synthetic-compile-only' if args.ci_fixtures else 'private-retail-ui',
            'sdk_commit': json.loads((ROOT/'sdk.lock.json').read_text())['commit'],
            'sources': {public_path(p): input_hashes[str(p.resolve())] for p in source_inputs},
            'headers': {public_path(p): input_hashes[str(p)] for p in header_files}}
    meta['mxu_isa'] = mxu_isa
    bda.with_suffix('.build.json').write_text(json.dumps(meta, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    if not args.no_dist:
        dist = ROOT / 'dist'
        dist.mkdir(exist_ok=True)
        shutil.copyfile(bda, dist / '仙剑3.bda')
        shutil.copyfile(bda.with_suffix('.build.json'), dist / 'H1PAL3.build.json')
        (dist / '仙剑3.bda.sha256').write_text(meta['sha256'] + '  仙剑3.bda\n', encoding='utf-8')
    print(json.dumps({k: meta[k] for k in ('title', 'sha256', 'size')}, ensure_ascii=False, indent=2))
    print(run([tc / 'mipsel-none-elf-size.exe', elf]))

if __name__ == '__main__':
    main()
