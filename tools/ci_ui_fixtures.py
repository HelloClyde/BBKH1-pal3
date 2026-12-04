"""Synthetic zero-art headers for compile checks only, never a game release."""
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
NAMES=('pal3_menu_font.inc','pal3_title_cloud_art.inc','pal3_game_ui_assets.inc',
       'pal3_combat_ui_assets.inc','pal3_ui_monsters.inc')
def prepare(output):
    output=output.resolve()
    if not output.is_relative_to((ROOT/'build').resolve()):raise ValueError('CI fixtures must stay under build/')
    output.mkdir(parents=True,exist_ok=True)
    for name in NAMES[2:]:(output/name).write_bytes((ROOT/'reference/ui-layout'/name).read_bytes())
    fonts=['/* Synthetic compile fixture; no retail glyphs. */']
    for size in (9,10):
        stride=((size+1)//2)*size
        fonts += [f'static const pal3_font_info_disk_t menu_font_{size}_info = {{1,{size},{size},5,{stride},PAL3_FONT_ALPHA4}};',
          f'static const pal3_font_glyph_disk_t menu_font_{size}_glyphs[] = {{{{63,0}}}};',
          f'static const u8 menu_font_{size}_pixels[{stride}] = {{0}};',
          f'static const pal3_font_asset_t menu_font_{size} = {{.info=&menu_font_{size}_info,.glyphs=menu_font_{size}_glyphs,.bitmaps=menu_font_{size}_pixels,.glyph_count=1,.bitmap_size={stride}}};']
    (output/NAMES[0]).write_text('\n'.join(fonts)+'\n')
    clouds=['/* Synthetic compile fixture; no retail pixels. */',
      'static const u16 ci_cloud_pixels[1]={0};','static const u8 ci_cloud_alpha[1]={0};',
      'static const pal3_image_info_disk_t ci_cloud_info={1,1,2,1,1,3};',
      'static const u16 title_cloud_original_width[18]={1};',
      'static const pal3_image_asset_t title_cloud_art[20]={']
    clouds += ['{.info=&ci_cloud_info,.pixels=ci_cloud_pixels,.alpha=ci_cloud_alpha,.alpha_size=1},']*20
    clouds+=['};'];(output/NAMES[1]).write_text('\n'.join(clouds)+'\n')
    (output/'pal3_field_art.inc').write_text('/* Synthetic compass; no retail pixels. */\nstatic const u16 field_compass_pixels[4096]={0};\nstatic const u8 field_compass_alpha[4096]={0};\n')
    ski=['/* Synthetic compile fixture; no retail pixels. */','static const pal3_image_asset_t ski_ui_art[11]={']
    ski+=['{.info=&ci_cloud_info,.pixels=ci_cloud_pixels,.alpha=ci_cloud_alpha,.alpha_size=1},']*11
    # Cloud fixture symbols live in frontend.c; give the renderer its own data.
    ski='\n'.join(ski+['};']).replace('ci_cloud_', 'ci_ski_')
    ski='static const u16 ci_ski_pixels[1]={0};\nstatic const u8 ci_ski_alpha[1]={0};\nstatic const pal3_image_info_disk_t ci_ski_info={1,1,2,1,1,3};\n'+ski+'\n'
    (output/'pal3_ski_ui_art.inc').write_text(ski)
    flight='static const u16 ci_flight_pixels[1]={0};\nstatic const u8 ci_flight_alpha[1]={0};\nstatic const pal3_image_info_disk_t ci_flight_info={1,1,2,1,1,3};\nstatic const pal3_image_asset_t sword_flight_art[2]={{.info=&ci_flight_info,.pixels=ci_flight_pixels,.alpha=ci_flight_alpha,.alpha_size=1},{.info=&ci_flight_info,.pixels=ci_flight_pixels,.alpha=ci_flight_alpha,.alpha_size=1}};\n'
    (output/'pal3_sword_flight_art.inc').write_text(flight)
    return output
