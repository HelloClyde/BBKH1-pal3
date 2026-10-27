"""Append the complete licensed retail battle UI to the current H1 resources.

Transparent lower-left image anchors are retained; no substitute UI is drawn.
The prior release and Steam installation are read-only inputs.
"""
from pathlib import Path
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import sys
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from extract_title_resources import RetailLibrary, pack_image, b
from pal3_storage import encode_storage_blob, decode_storage_blob
from pack_font import decode_font_pack, encode_font_pack, locate_font
from pal3_gdb import read_combat_database
from pack_asset_bundle import build_asset_bundle, write_asset_bundle


def sha(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def enum(path):
    return 'BUI_' + re.sub(r'[^A-Z0-9]+', '_', path.removeprefix('ui/combat/').removesuffix('.tga').upper())


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--install', type=Path, required=True)
    ap.add_argument('--source', type=Path, default=ROOT/'build/resources-ui3d/PAL3')
    ap.add_argument('--output', type=Path, default=ROOT/'build/resources-combat-ui/PAL3')
    ap.add_argument('--report', type=Path, default=ROOT/'build/reports/combat-ui-extraction.json')
    args = ap.parse_args()
    source, output = args.source.resolve(), args.output.resolve()
    if source == output or source in output.parents or not output.is_relative_to(ROOT):
        raise ValueError('Use a separate workspace output')
    for path in source.rglob('*'):
        if path.is_file() and path.name not in ('PAL3.PAK', 'PAL3.PAK.LST'):
            target = output/path.relative_to(source)
            target.parent.mkdir(parents=True, exist_ok=True)
            if not target.exists():
                if path.name == 'manifest.p3m':
                    shutil.copy2(path, target)
                else:
                    os.link(path, target)
    archive = b.CpkArchive(args.install/'basedata/basedata.cpk', b.LzoDecoder(b.locate_lzo(None)))
    library = RetailLibrary(archive)
    paths = sorted({p for p in library.entries if p.startswith('ui/combat/') and p.endswith('.tga')} |
                   {p for p in archive.entries if p.startswith('ui/combat/') and p.endswith('.tga')})
    sheets = [Image.new('RGBA', (512, 1024)) for _ in range(6)]
    positions = [[0, 0, 0] for _ in range(6)]
    records = []
    for path in paths:
        image = library.read(path)
        group = 0 if '/state/' in path else 1 if '/attacksequen/' in path else 3 if '/result/' in path else 2
        if re.search(r'/control/(magiclist|skilllist|itemlist|scrollbar)/', path):
            group = 4
        elif re.search(r'/control/(ai|lineup|protect)/', path):
            group = 5
        scale = 272/600 if group < 2 or group == 3 else 0.65
        bounds = image.getchannel('A').getbbox() or (0, 0, 1, 1)
        # Resample the complete original canvas first, preserving the alignment
        # of adjoining widgets and all four command/button state images.
        full = image.resize((max(1, round(image.width*scale)), max(1, round(image.height*scale))), Image.Resampling.LANCZOS)
        crop = full.getchannel('A').getbbox() or (0, 0, 1, 1)
        sprite = full.crop(crop)
        x, y, row = positions[group]
        if x + sprite.width > 512:
            x, y, row = 0, y + row + 2, 0
        if y + sprite.height > 1024:
            raise ValueError('Combat atlas overflow: ' + path)
        sheets[group].alpha_composite(sprite, (x, y))
        records.append(dict(path=path, id=enum(path), sheet=group,
                            rect=[x, y, *sprite.size], offset=[crop[0], crop[1]-full.height],
                            original_size=list(image.size), scale=scale,
                            rgba_sha256=hashlib.sha256(image.tobytes()).hexdigest()))
        positions[group] = [x + sprite.width + 2, y, max(row, sprite.height)]
    def custom(image, name, group, original, source_rect=None):
        x, y, row = positions[group]
        if x + image.width > 512:
            x, y, row = 0, y + row + 2, 0
        if y + image.height > 1024:
            raise ValueError('Custom battle atlas overflow: ' + name)
        sheets[group].alpha_composite(image, (x, y))
        records.append(dict(path=name, id=name, sheet=group, rect=[x,y,*image.size],
                            offset=[0,0], original_size=list(image.size), scale=1,
                            source_path=original,source_rect=source_rect,
                            rgba_sha256=hashlib.sha256(image.tobytes()).hexdigest()))
        positions[group]=[x+image.width+2,y,max(row,image.height)]
    digits = library.read('gbdata/number.tga')
    for group_name, size, group in [('SMALL',(3,5),0),('NORMAL',(5,8),2),('FLOAT',(10,14),2)]:
        for digit in range(10):
            col, row = digit%4, digit//4
            rect=[col*32,round(row*128/3),(col+1)*32,round((row+1)*128/3)]
            custom(digits.crop(rect).resize(size,Image.Resampling.LANCZOS),f'BUI_DIGIT_{group_name}{digit}',group,'gbdata/number.tga',rect)
    def stretch_panel(path, size):
        original=library.read(path);panel=original.crop(original.getchannel('A').getbbox())
        panel=panel.resize((size[0], max(32,round(panel.height*0.65))),Image.Resampling.LANCZOS)
        # Preserve the authored top/bottom ornaments and extend the flat body.
        cut=panel.height//2;result=Image.new('RGBA',size)
        result.paste(panel.crop((0,0,panel.width,cut)),(0,0))
        result.paste(panel.crop((0,cut,panel.width,cut+1)).resize((size[0],size[1]-panel.height+1)),(0,cut))
        result.paste(panel.crop((0,cut+1,panel.width,panel.height)),(0,size[1]-(panel.height-cut-1)))
        return result
    custom(stretch_panel('ui/combat/dialog.tga',(171,110)),'BUI_DESCRIPTION_PANEL',2,'ui/combat/dialog.tga')
    custom(stretch_panel('ui/combat/result/panel/levelup.tga',(330,164)),'BUI_REWARD_PANEL',3,'ui/combat/result/panel/levelup.tga')
    custom(library.read('ui/combat/control/itemlist/selpic.tga').resize((140,13),Image.Resampling.LANCZOS),
           'BUI_LIST_SELECTION',4,'ui/combat/control/itemlist/selpic.tga')
    digest = hashlib.sha256(library.tli + json.dumps(library.used, sort_keys=True).encode()).digest()
    additions, files = [], []
    preview = ROOT/'build/combat-ui-artwork'
    preview.mkdir(exist_ok=True)
    for group, sheet in enumerate(sheets):
        _, y, row = positions[group]
        sheet = sheet.crop((0, 0, 512, (y + row + 15)//16*16))
        path = f'ui/battle/sheet{group}.p3i'
        data = pack_image(sheet, digest)
        b.write_atomic(output/path, encode_storage_blob(data))
        sheet.save(preview/f'sheet{group}.png')
        additions.append(b.ManifestInput(6, path, data))
        files.append(dict(path=path, kind=6, dimensions=list(sheet.size), sha256=hashlib.sha256(data).hexdigest()))
    database = read_combat_database(archive.read('cbdata/pal3_softstar.gdb'))
    descriptions = {str(obj.item_id): obj.description.replace('$', '\n') for obj in database.items.values()}
    skill_descriptions = {str(obj.skill_id): obj.description.replace('$', '\n') for obj in database.skills.values()}
    _, _, previous, _ = decode_font_pack(decode_storage_blob((source/'ui/game/font.p3f').read_bytes()))
    texts = ''.join(descriptions.values()) + ''.join(skill_descriptions.values())
    texts += '精气神武防速运等级经验金钱获得物品升级风雷水火土双仙术特技道具恢复攻击仙宝名称耗神耗气级别次数数量请选择目标全体敌方我方无法使用气神不足全力谨慎自动手动确定取消返回翻页守护阵型死亡逃跑失败成功回避暴击未习得无物品技能效果消失禁眠乱狂壁界隐镜定缚毒风雷水火土精气神增加减少'
    texts += (ROOT/'src/combat_ui.c').read_text(encoding='utf-8')
    font_path = locate_font()
    font = ImageFont.truetype(str(font_path), 10)
    glyphs = {}
    for cp in sorted(set(previous) | {ord(c) for c in texts if ord(c) >= 128}):
        image = Image.new('1', (10, 10))
        ImageDraw.Draw(image).text((0, 0), chr(cp), font=font, fill=1, anchor='lt')
        glyph = bytearray(20)
        for y in range(10):
            for x in range(10):
                if image.getpixel((x, y)):
                    glyph[y*2+x//8] |= 1 << (7-x%8)
        glyphs[cp] = bytes(glyph)
    font_data = encode_font_pack(glyphs, hashlib.sha256(font_path.read_bytes()).digest(), width=10, height=10)
    path = 'ui/battle/font.p3f'
    b.write_atomic(output/path, encode_storage_blob(font_data))
    additions.append(b.ManifestInput(4, path, font_data))
    files.append(dict(path=path, kind=4, glyphs=len(glyphs), sha256=hashlib.sha256(font_data).hexdigest()))
    manifest = b.upsert_manifest_entries((source/'manifest.p3m').read_bytes(), additions)
    b.write_atomic(output/'manifest.p3m', manifest)
    lines = ['/* Generated from licensed retail battle UI; lower-left anchors. */', 'enum pal3_battle_sprite_id {']
    lines += ['    ' + rec['id'] + ',' for rec in records]
    lines += ['    BUI_SPRITE_COUNT', '};', 'static const pal3_battle_sprite_t battle_sprites[] = {']
    lines += ['    {' + ','.join(map(str, [*rec['rect'], *rec['offset'], rec['sheet']])) + '}, /* ' + rec['path'] + ' */' for rec in records]
    lines += ['};', 'static const pal3_battle_description_t battle_item_descriptions[] = {']
    lines += ['    {' + key + 'u,' + json.dumps(value, ensure_ascii=False) + '},' for key, value in descriptions.items()]
    lines += ['};', 'static const pal3_battle_description_t battle_skill_descriptions[] = {']
    lines += ['    {' + key + 'u,' + json.dumps(value, ensure_ascii=False) + '},' for key, value in skill_descriptions.items()]
    lines += ['};', 'static const pal3_battle_head_t battle_heads[] = {']
    for ident in (101, 104, 106, 107, 102):
        lines.append(f'    {{{ident}u,BUI_ATTACKSEQUEN_{ident}}},')
    for actor in database.actors.values():
        stem = actor.icon_id.lower() if actor.icon_id else actor.model_id.lower()
        candidates = [f'ui/combat/attacksequen/{stem}.tga', f'ui/combat/attacksequen/{actor.model_id.lower()}.tga']
        path = next((p for p in candidates if p in paths), None)
        if path:
            lines.append(f'    {{{actor.actor_id}u,{enum(path)}}},')
    lines += ['};', '']
    header = ROOT/'include/pal3_combat_ui_assets.inc'
    header.write_text('\n'.join(lines), encoding='utf-8')
    # Reuse the preceding release's expansion policy; all earlier PAK members
    # must remain byte-for-byte equal, checked independently by the verifier.
    bundle_bytes, member_count = write_asset_bundle(output, storage_policy=(source/'PAL3.PAK').read_bytes())
    report = dict(ok=True, source=str(source), output=str(output), sprites=records, images=files,
                  originals=library.used, base_manifest_sha256=sha(source/'manifest.p3m'),
                  base_bundle_sha256=sha(source/'PAL3.PAK'), manifest_sha256=sha(output/'manifest.p3m'),
                  bundle_sha256=sha(output/'PAL3.PAK'), layout_sha256=sha(header),
                  retail_layout_sha256=sha(ROOT/'build/battle-ui-research/retail-layout.json'),
                  hardware_verified=False)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(dict(ok=True, sprites=len(records), added_files=len(files), bundle_bytes=bundle_bytes,
                          manifest_sha256=report['manifest_sha256']), ensure_ascii=False), flush=True)


if __name__ == '__main__':
    main()
