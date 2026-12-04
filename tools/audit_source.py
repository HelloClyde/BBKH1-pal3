"""Audit the tracked source inventory, excluding the pinned SDK gitlink."""
import hashlib,json,re,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
SHOTS={'docs/screenshots/title.png','docs/screenshots/save-menu.png','docs/screenshots/loaded-scene.png'}
BLOCKED={'.bda','.exe','.dll','.dat','.log','.pak','.cpk','.rst','.nand','.iso','.zip','.tar','.xz','.zst','.7z','.tga','.dds','.ico','.ttf','.otf'}
def inventory():
    raw=subprocess.check_output(['git','ls-files','--stage','-z'],cwd=ROOT)
    paths=[]
    for entry in raw.decode('utf-8').split('\0'):
        if not entry:continue
        mode_sha,path=entry.split('\t',1)
        if mode_sha.startswith('160000 '):
            if path!='sdk':raise ValueError('Unexpected gitlink '+path)
            continue
        paths.append(path)
    return sorted(paths)
def audit():
    files=inventory();issues=[]
    for name in files:
        p=ROOT/name;suffix=p.suffix.lower()
        if name.startswith(('private/','build/','dist/','.tools/')):issues.append('Private/generated path: '+name)
        if suffix in BLOCKED or suffix.startswith('.p3'):issues.append('Binary/game data: '+name)
        if suffix in {'.png','.jpg','.jpeg','.webp'} and name not in SHOTS:issues.append('Unapproved picture: '+name)
        if p.name in ('pal3_menu_font.inc','pal3_title_cloud_art.inc','pal3_field_art.inc','pal3_ski_ui_art.inc','pal3_sword_flight_art.inc'):issues.append('Embedded private artwork: '+name)
        if name.startswith('reference/ui-layout/'):
            for s in re.findall(r'"(?:[^"\\]|\\.)*"',p.read_text(encoding='utf-8')):
                if s!='""':issues.append('Retail description in layout: '+name);break
    lock=json.loads((ROOT/'sdk.lock.json').read_text())
    staged=subprocess.check_output(['git','ls-files','--stage','sdk'],cwd=ROOT,text=True).split()
    if not staged or staged[0]!='160000' or staged[1]!=lock['commit']:issues.append('SDK gitlink does not match lock')
    if lock['url'] not in (ROOT/'.gitmodules').read_text():issues.append('SDK URL mismatch')
    if issues:raise ValueError('\n'.join(issues))
    return files
def main():
    files=audit();print(json.dumps(dict(ok=True,tracked_files=len(files),sdk='067fe072477861dfc8949d7b1a55279fb92d2548',private_game_data=False)))
if __name__=='__main__':main()
