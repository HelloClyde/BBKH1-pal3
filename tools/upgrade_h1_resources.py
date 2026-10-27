"""Re-extract H1 textures from the owner's Steam CPKs, retaining game data.

Texture sections, viewport metadata and original MV3 corner UVs are restored.
Vertex positions, topology, NAV, NPC, script, combo clocks, audio and movie
bytes are preserved and checked.
Output must be a separate directory from both the source and Steam install.
"""
from __future__ import annotations
import argparse, hashlib, io, json, shutil, struct, sys, time
from collections import OrderedDict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/legacy_assets'))
import build_assets as b
import pal3_convert as conv
from pal3_pack import parse_pack, build_pack, SectionPayload, SectionType as S
from pal3_storage import decode_storage_blob, encode_storage_blob
from PIL import Image
from audit_actor_uv import canonical_mv3_pack


def patch(data, replacements, digest):
    p = parse_pack(decode_storage_blob(data))
    sections = [replacements.get(s.type, SectionPayload(s.type, bytes(s.data), s.count, s.stride, s.flags))
                for s in p.sections]
    result = build_pack(p.magic, sections, digest, flags=p.flags)
    q = parse_pack(result)
    for s in p.sections:
        if s.type not in replacements:
            assert bytes(s.data) == bytes(q.section(s.type).data), hex(s.type)
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--install', type=Path, required=True)
    ap.add_argument('--source', type=Path, default=ROOT/'build/resources/PAL3')
    ap.add_argument('--output', type=Path, default=ROOT/'build/resources-h1-native/PAL3')
    ap.add_argument('--report', type=Path, default=ROOT/'build/reports/h1-native-resources.json')
    args = ap.parse_args()
    src, out, install = (p.resolve() for p in (args.source, args.output, args.install))
    if out == src or src in out.parents or out == install or install in out.parents:
        raise ValueError('Use a separate output directory')
    started = time.monotonic()
    out.mkdir(parents=True, exist_ok=True)
    # Keep validated timeline/audio/movie data verbatim; never rewrite originals.
    for p in src.rglob('*'):
        if p.is_file() and p.name not in ('PAL3.PAK', 'PAL3.PAK.LST'):
            target = out/p.relative_to(src)
            if not target.exists():
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(p, target)
    decoder = b.LzoDecoder(b.locate_lzo(None))
    archives = {}
    def archive(name):
        key = name.upper().removesuffix('.CPK')
        if key not in archives:
            path = install/'basedata/basedata.cpk' if key == 'BASEDATA' else install/'scene'/f'{key}.cpk'
            archives[key] = b.CpkArchive(path, decoder)
        return archives[key]
    base = archive('BASEDATA')
    cache = OrderedDict()
    original_texture = conv.rgb565_texture
    histogram = {}
    def texture(image, width, height):
        key = (hashlib.sha256(image.convert('RGBA').tobytes()).digest(), image.size, width, height)
        histogram[str(image.size)] = histogram.get(str(image.size), 0) + 1
        if key not in cache:
            cache[key] = original_texture(image, width, height)
            if len(cache) > 128: cache.popitem(last=False)
        cache.move_to_end(key)
        return cache[key]
    conv.rgb565_texture = texture
    manifest = (src/'manifest.p3m').read_bytes()
    records = []
    # Animation vertices are retained verbatim below. Replaying every animated
    # CVD key is unnecessary for checking the unchanged material/triangle map.
    conv.build_cold_weapon_animation = lambda *args, **kwargs: None
    for path in sorted(src.rglob('*.p3s')):
        relative = path.relative_to(src).as_posix()
        old_data = path.read_bytes(); old = parse_pack(decode_storage_blob(old_data))
        target = parse_pack(decode_storage_blob((out/relative).read_bytes()))
        if struct.unpack('<2I', target.section(S.SCENE_INFO).data[:8]) == (480,272):
            replacement = decode_storage_blob((out/relative).read_bytes())
            assert all(bytes(s.data) == bytes(target.section(s.type).data) for s in old.sections
                       if s.type not in (S.SCENE_INFO, S.SCENE_TEXTURES)), relative
            manifest = b.replace_manifest_entry_metadata(manifest, relative, replacement, expected_kind=1)
            records.append(dict(path=relative, textures=target.section(S.SCENE_TEXTURES).count, size=128,
                sha256=hashlib.sha256(replacement).hexdigest(), preserved_geometry=True))
            continue
        group, name = path.stem.split('_', 1) if '_' in path.stem else ('CB', path.stem)
        digest = hashlib.sha256(b'H1-native-Steam-textures-v1\0')
        animation = old.section(S.SCENE_OBJECT_ANIMATIONS)
        animated_ids = [struct.unpack_from('<H', animation.data, i*animation.stride)[0]
                        for i in range(animation.count)]
        if group.upper() == 'CB':
            a = base; directory = f'cbscene/{name.lower()}'; map_name = name.lower(); nodes = ()
        else:
            scene = b.read_scn(archive(group).read(name+'.scn'))
            a = archive(scene.cpk_name); map_name = scene.scene_base_name.lower()
            directory = b.scene_map_directory(a, map_name); nodes = scene.nodes
        triangles, pixels, names, *_ = conv.build_world_map(a, digest, nodes, base,
            subscene=name, map_directory=directory, map_name=map_name, animated_object_ids=())
        # Fourfold texel dimensions / fourfold smaller fraction preserve UVs.
        encoded = b''.join(struct.pack('<'+'hhhii'*3+'2B',
            *(v for vertex in vertices for v in vertex), tex, flags)
            for vertices, tex, flags in triangles)
        if encoded != bytes(old.section(S.SCENE_TRIANGLES).data):
            raise ValueError(f'Geometry/material ordering changed: {relative}')
        info = list(struct.unpack('<6I2i', old.section(S.SCENE_INFO).data))
        assert len(names) == info[3]
        info[:2] = [480, 272]; info[4:6] = [128, 128]
        info[6] = round((751 if info[6] <= 400 else info[6])*272/240)
        info[7] = round(info[7]*272/240)
        raw = struct.pack(f'<{len(pixels)}H', *pixels)
        replacement = patch(old_data, {
            S.SCENE_INFO: SectionPayload(S.SCENE_INFO, struct.pack('<6I2i', *info), 1, 32),
            S.SCENE_TEXTURES: SectionPayload(S.SCENE_TEXTURES, raw, len(names), 128*128*2),
        }, digest.digest())
        b.write_atomic(out/relative, encode_storage_blob(replacement))
        manifest = b.replace_manifest_entry_metadata(manifest, relative, replacement, expected_kind=1)
        records.append(dict(path=relative, textures=len(names), size=128,
            sha256=hashlib.sha256(replacement).hexdigest(), preserved_geometry=True))
        if len(records)%20 == 0: print(f'Scenes {len(records)}/518 ({time.monotonic()-started:.0f}s)', flush=True)
    # The original actor geometry has already been validated. Decode only texture
    # names/materials; preserve the exact recovered MV3 frames and combo clocks.
    conv.convert_mv3_geometry = lambda mv3: ([[]], [])
    conv.convert_legacy_actor_geometry = lambda msh, mov: ([[]], [])
    from pal3_combo_weapon import weapon_items
    weapons = list(weapon_items(base.read('cbdata/weapon.attrib')))
    special = {b.SAILING_ACTOR_ID: 'subgame/row/q17/q17/q17.pol'}
    # Use the same named original POL sources as the existing builder.
    for ident, action, resource, source in b.SKI_ACTOR_SPECS: special[ident] = source
    for count, (ident, action, relative, flags, vertices) in enumerate(sorted(b.decode_manifest_actor_entries(manifest)), 1):
        old_data = (src/relative).read_bytes(); old = parse_pack(decode_storage_blob(old_data))
        target = parse_pack(decode_storage_blob((out/relative).read_bytes()))
        role=Path(relative).stem.split('_',1)[0].lower()
        mv3_source=f'role/{role}/{action}.mv3'.lower()
        if '_TEX_' in Path(relative).stem:
            spec=next(s for s in b.ADDITIONAL_ACTOR_TEXTURES if s[0].lower()==role and s[3].upper()==action.upper())
            mv3_source=f'role/{role}/{spec[1]}.mv3'.lower()
        def canonical_actor(raw):
            return canonical_mv3_pack(raw,base.read(mv3_source)) if mv3_source in base.entries else raw
        if struct.unpack_from('<I', target.section(S.ACTOR_INFO).data, 12)[0] == 256:
            replacement = canonical_actor(decode_storage_blob((out/relative).read_bytes()))
            target=parse_pack(replacement)
            assert all(bytes(s.data) == bytes(target.section(s.type).data) for s in old.sections
                       if s.type not in (S.ACTOR_INFO, S.ACTOR_TEXTURE,S.ACTOR_TRIANGLES)), relative
            b.write_atomic(out/relative,encode_storage_blob(replacement))
            manifest = b.replace_manifest_entry_metadata(manifest, relative, replacement, expected_kind=2)
            records.append(dict(path=relative, textures=target.section(S.ACTOR_TEXTURE).count, size=256,
                sha256=hashlib.sha256(replacement).hexdigest(), preserved_geometry=True))
            continue
        digest = hashlib.sha256(b'H1-native-Steam-textures-v1\0')
        if 60000 <= ident < 60000+len(weapons):
            item = weapons[ident-60000]; model = item['model']; image = item['image']
            source = f'weapon/{model}/{model}{image}.dds'
            if source == 'weapon/wcc/wcc2.dds' and source not in base.entries: source = 'weapon/wcc/wcc2 .dds'
            data = base.read(source); digest.update(data)
            textures = [texture(Image.open(io.BytesIO(data)), 256, 256)]
        elif '_TEX_' in Path(relative).stem:
            role = Path(relative).stem.split('_', 1)[0].lower()
            spec = next(s for s in b.ADDITIONAL_ACTOR_TEXTURES if s[0].lower() == role and s[3].upper() == action.upper())
            *_, textures, _duration = conv.build_role_from_path(base, digest,
                f'role/{spec[0]}/{spec[1]}.mv3', f'role/{spec[0]}/{spec[2]}.tga')
        elif ident in special:
            *_, textures, _duration = conv.build_role_from_pol_path(base, digest, special[ident])
        else:
            role = Path(relative).stem.split('_', 1)[0].lower()
            mv3 = f'role/{role}/{action}.mv3'.lower()
            if mv3 in base.entries:
                *_, textures, _duration = conv.build_role_from_path(base, digest, mv3, b.ACTOR_TEXTURE_OVERRIDES.get(role))
            else:
                *_, textures, _duration = conv.build_role_from_legacy_path(base, digest, role, action)
        info = list(struct.unpack('<6I', old.section(S.ACTOR_INFO).data))
        assert len(textures) == info[5], relative
        info[3:5] = [256, 256]
        flat = [p for pixels in textures for p in pixels]
        replacement = patch(old_data, {
            S.ACTOR_INFO: SectionPayload(S.ACTOR_INFO, struct.pack('<6I', *info), 1, 24),
            S.ACTOR_TEXTURE: SectionPayload(S.ACTOR_TEXTURE, struct.pack(f'<{len(flat)}H', *flat), len(textures), 256*256*2),
        }, digest.digest())
        replacement=canonical_actor(replacement)
        b.write_atomic(out/relative, encode_storage_blob(replacement))
        manifest = b.replace_manifest_entry_metadata(manifest, relative, replacement, expected_kind=2)
        records.append(dict(path=relative, textures=len(textures), size=256,
            sha256=hashlib.sha256(replacement).hexdigest(), preserved_geometry=True))
        if count%100 == 0: print(f'Actors {count}/1549 ({time.monotonic()-started:.0f}s)', flush=True)
    m = parse_pack(decode_storage_blob(manifest)); info = list(struct.unpack('<4I', m.section(S.MANIFEST_INFO).data))
    info[:2] = [480, 272]
    manifest = patch(manifest, {S.MANIFEST_INFO: SectionPayload(S.MANIFEST_INFO, struct.pack('<4I', *info), 1, 16)},
                     hashlib.sha256(b'H1-native-viewport-v1\0'+manifest).digest())
    b.write_atomic(out/'manifest.p3m', manifest)
    report = dict(ok=True, install=str(install), source=str(src), output=str(out),
        resolution=[480,272], uv_fraction_bits=5, scene_texture_size=128, actor_texture_size=256,
        original_texture_dimensions=histogram, seconds=round(time.monotonic()-started, 2),
        manifest_sha256=hashlib.sha256(manifest).hexdigest(), records=records)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(json.dumps({k:v for k,v in report.items() if k != 'records'}, ensure_ascii=False), flush=True)


if __name__ == '__main__': main()
