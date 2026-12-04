"""Regenerate private retail UI inputs from the owner's licensed installation.

Only private/ is written. No game file or converted resource pack is changed.
"""
import argparse,hashlib,json,re,subprocess,sys
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pal3_formats import CpkArchive,LzoDecoder
from pal3_convert import locate_lzo
from pal3_gdb import read_combat_database
def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--install',type=Path,required=True)
    ap.add_argument('--lzo',type=Path)
    a=ap.parse_args();out=ROOT/'private/generated';out.mkdir(parents=True,exist_ok=True)
    archive=CpkArchive(a.install/'basedata/basedata.cpk',LzoDecoder(locate_lzo(a.lzo)))
    gdb=archive.read('cbdata/pal3_softstar.gdb');db=read_combat_database(gdb)
    fields={'ui_items':(db.items,True),'ui_skills':(db.skills,True),'ui_monsters':(db.actors,True),
       'ui_monster_texts':(db.actors,False),'battle_item_descriptions':(db.items,False),
       'battle_skill_descriptions':(db.skills,False)}
    for template in sorted((ROOT/'reference/ui-layout').glob('*.inc')):
        table=None;lines=[]
        for line in template.read_text(encoding='utf-8').splitlines():
            m=re.match(r'static const \w+ (\w+)\[\]',line)
            if m:table=m[1]
            m=re.match(r'^(\s*\{(\d+)u,.*?)""(\},?\s*)$',line)
            if m and table in fields:
                objects,strip=fields[table];desc=objects[int(m[2])].description.replace('$','\n')
                if strip:desc=desc.strip()
                line=m[1]+json.dumps(desc,ensure_ascii=False)+m[3]
            lines.append(line)
        (out/template.name).write_text('\n'.join(lines)+'\n',encoding='utf-8')
    for tool,target in [('extract_menu_fonts.py','pal3_menu_font.inc'),('extract_title_clouds.py','pal3_title_cloud_art.inc'),('extract_field_art.py','pal3_field_art.inc'),('extract_ski_ui.py','pal3_ski_ui_art.inc'),('extract_sword_flight.py','pal3_sword_flight_art.inc')]:
        cmd=[sys.executable,str(ROOT/'tools'/tool),'--install',str(a.install),'--output',str(out/target),
             '--report',str(ROOT/'private'/(tool+'.json'))]
        if a.lzo:cmd+=['--lzo',str(a.lzo)]
        subprocess.run(cmd,check=True)
    icon=ROOT/'private/icon.png'
    if not icon.exists():
        with Image.open(a.install/'icon.ico') as im:im.convert('RGBA').save(icon)
    receipt=dict(source_gdb_sha256=hashlib.sha256(gdb).hexdigest(),
        generated={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in out.glob('*.inc')},
        private_data=True,redistribution_rights_granted=False)
    (ROOT/'private/generation.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print('Private inputs generated under private/; keep them out of source archives.')
if __name__=='__main__':main()
