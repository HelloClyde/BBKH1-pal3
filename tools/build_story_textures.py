"""Repair missing scripted actor textures without rewriting the main PAK.

Read the owner's existing manifest/scripts and retail CPK. Emit only missing
texture packs and a replacement manifest, for the existing selected A/B drive.
Geometry, UVs, texture dimensions and timing come from a verified sibling pack.
"""
from pathlib import Path
import argparse
import hashlib
import io
import json
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'tools/legacy_assets')]
import build_assets as b
from audit_actor_uv import canonical_mv3_pack, compare, mv3_uv
from pal3_pack import parse_pack, build_pack, SectionPayload, SectionType as S
from pal3_storage import decode_storage_blob, encode_storage_blob
from pack_asset_bundle import bundle_path_hash
from PIL import Image


class Resources:
    def __init__(self, root):
        self.root = Path(root)
        self.index = {}
        self.bundle = self.root / 'PAL3.PAK'
        with self.bundle.open('rb') as f:
            magic, version, count, index, data, size = struct.unpack('<4s5I', f.read(24))
            if (magic, version, index, size) != (b'P3R1', 1, 24, self.bundle.stat().st_size):
                raise ValueError('Invalid existing resource bundle')
            f.seek(index)
            self.index = {h: (o, n) for h, o, n in struct.iter_unpack('<3I', f.read(count * 12))}

    def read(self, name):
        loose = self.root / name
        if loose.is_file():
            return decode_storage_blob(loose.read_bytes())
        offset, size = self.index[bundle_path_hash(name)]
        with self.bundle.open('rb') as f:
            f.seek(offset)
            return decode_storage_blob(f.read(size))


def texture_references(raw, name):
    """Inspect actual converted opcode 116 operands, retaining source locations."""
    pack = parse_pack(raw)
    code = pack.section(S.SCRIPT_CODE)
    constants = bytes(pack.section(S.SCRIPT_CONSTANTS).data)
    rows = list(struct.iter_unpack('<4HI6I', code.data))
    result = []
    for proc in struct.iter_unpack('<8I', pack.section(S.SCRIPT_PROCEDURES).data):
        for row in rows[proc[1]:proc[1] + proc[2]]:
            if row[0] != 116:
                continue
            if row[2] != 2 or (row[3] >> 2) & 3 != 2:
                raise ValueError('Invalid SetRoleTexture operands')
            offset = row[6]
            end = constants.find(b'\0', offset)
            if end < offset:
                raise ValueError('Invalid texture string')
            texture = constants[offset:end].decode('ascii')
            match = re.fullmatch(r'(\d+)(?:_([A-Za-z]+))?', texture)
            if not match:
                raise ValueError('Unrecognized scripted actor texture: ' + texture)
            result.append(dict(script=name, procedure=proc[0], pc=row[4], role=row[5],
                               texture=texture, actor=int(match[1]),
                               action=texture.replace('_', '').upper()))
    return result


def audit(manifest, resources):
    actors = {(actor, action.upper()) for actor, action, *_ in b.decode_manifest_actor_entries(manifest)}
    refs = []
    scripts = 0
    for name, (kind, *_) in b.decode_manifest_file_entries(manifest).items():
        if kind == b.ENTRY_SCRIPT:
            refs.extend(texture_references(resources.read(name), name))
            scripts += 1
    missing = [r for r in refs if (r['actor'], r['action']) not in actors]
    return dict(scripts=scripts, references=refs, missing=missing)


def resize_texture(pixels, size):
    """Match the existing RGB565 -> RGBA -> Lanczos H1 atlas conversion."""
    from pal3_convert import rgb565_texture
    if size == 256:
        return struct.pack('<' + 'H' * len(pixels), *pixels)
    image = Image.new('RGBA', (256, 256))
    image.putdata([((c >> 11) << 3 | (c >> 11) >> 2,
                    ((c >> 5) & 63) << 2 | ((c >> 5) & 63) >> 4,
                    (c & 31) << 3 | (c & 31) >> 2,
                    0 if c == 0xf81f else 255) for c in pixels])
    resized = rgb565_texture(image, size, size)
    return struct.pack('<' + 'H' * len(resized), *resized)


def build(install, base, output):
    base, output = Path(base).resolve(), Path(output).resolve()
    if base == output or base in output.parents or output in base.parents:
        raise ValueError('Use a separate patch output directory')
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError('Patch output must be empty')
    resources = Resources(base)
    manifest = (base / 'manifest.p3m').read_bytes()
    before = audit(manifest, resources)
    specs = {(b.actor_runtime_id(role), action.upper()): (role, clip, texture, action)
             for role, clip, texture, action in b.ADDITIONAL_ACTOR_TEXTURES}
    actors = list(b.decode_manifest_actor_entries(manifest))
    archive = b.CpkArchive(Path(install) / 'basedata/basedata.cpk', b.LzoDecoder(b.locate_lzo(None)))
    generated, records = [], []
    for key in sorted({(r['actor'], r['action']) for r in before['missing']}):
        role, clip, texture, action = specs[key]
        # The neutral texture has the identical authored C11 topology/UVs.
        sibling = next(row for row in actors if row[:2] == (key[0], role))
        template = resources.read(sibling[2])
        pack = parse_pack(template)
        source = f'role/{role}/{clip}.mv3'.lower()
        source_model = archive.read(source)
        uv = compare(pack, mv3_uv(source_model))
        if uv['status'] not in ('correct', 'legacy_v_reversed'):
            raise ValueError('Sibling UVs do not match the original actor: ' + repr(uv))
        # New source hashes must carry canonical UVs explicitly; they must not
        # depend on the historical hash catalogue's runtime V repair.
        template = canonical_mv3_pack(template, source_model)
        pack = parse_pack(template)
        assert compare(pack, mv3_uv(source_model))['status'] == 'correct'
        info = struct.unpack('<6I', pack.section(S.ACTOR_INFO).data)
        tex = pack.section(S.ACTOR_TEXTURE)
        if tex.count != 1 or info[3] != info[4]:
            raise ValueError('Texture override requires one square material')
        source_texture = f'role/{role}/{texture}.tga'.lower()
        raw_texture = archive.read(source_texture)
        # Use the same 256 -> H1 size filter as optimize_h1_textures.py.
        from pal3_convert import rgb565_texture
        pixels = rgb565_texture(Image.open(io.BytesIO(raw_texture)), 256, 256)
        pixels = resize_texture(pixels, info[3])
        raw = build_pack(pack.magic, [SectionPayload(s.type,
            pixels if s.type == S.ACTOR_TEXTURE else bytes(s.data),
            s.count, s.stride, s.flags) for s in pack.sections],
            hashlib.sha256(template + raw_texture).digest(), flags=pack.flags)
        actual = parse_pack(raw)
        for s in pack.sections:
            if s.type != S.ACTOR_TEXTURE:
                assert bytes(s.data) == bytes(actual.section(s.type).data)
        path = f'role/{role}_TEX_{action}.p3a'
        stored = encode_storage_blob(raw)
        b.write_atomic(output / path, stored)
        generated.append(b.ManifestInput(b.ENTRY_ACTOR, path, raw, actor_id=key[0],
                                        action=action, actor_vertex_count=info[1]))
        records.append(dict(relative=path, size=len(stored), sha256=hashlib.sha256(stored).hexdigest(),
                            source=source_texture, source_sha256=hashlib.sha256(raw_texture).hexdigest(),
                            template=sibling[2], texture_size=info[3],
                            template_uv=uv['status'], uv='correct'))
    if not generated:
        raise ValueError('No missing scripted textures')
    updated = b.upsert_manifest_entries(manifest, generated)
    b.write_atomic(output / 'manifest.p3m', updated)
    after = audit(updated, resources)
    assert not after['missing']
    old_entries = b.decode_manifest_file_entries(manifest)
    new_entries = b.decode_manifest_file_entries(updated)
    assert all(new_entries[n] == value for n, value in old_entries.items())
    return dict(ok=True, base_manifest_sha256=hashlib.sha256(manifest).hexdigest(),
                manifest_sha256=hashlib.sha256(updated).hexdigest(), records=records,
                scripts=after['scripts'], references=len(after['references']),
                missing_before=before['missing'], missing_after=after['missing'])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ('install', 'base', 'output', 'report'):
        p.add_argument('--' + name, type=Path, required=True)
    args = p.parse_args()
    result = build(args.install, args.base, args.output)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf8')
    print(json.dumps({k: v for k, v in result.items() if k not in ('missing_before', 'records')}))


if __name__ == '__main__':
    main()
