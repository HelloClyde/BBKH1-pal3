"""Check sustained cloud motion and fixed artwork in the production MIPS title."""
from pathlib import Path
import argparse
import hashlib
import json
import time
from PIL import Image
from title_mips import TitleMachine, ROOT
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_V0

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--bda', type=Path, required=True)
ap.add_argument('--output-dir', type=Path, required=True)
ap.add_argument('--resources', type=Path, default=ROOT/'build/resources-movie480/PAL3')
args = ap.parse_args()
out = args.output_dir.resolve(); out.mkdir(parents=True, exist_ok=True)
m = TitleMachine(args.bda, args.resources, out, 'fixture', 400)
m.plan = [('music', None), ('capture', 'clouds-0'), ('capture', 'clouds-1'),
          ('capture', 'clouds-2'), ('capture', 'clouds-3'), ('close', None)]
m.next_at = 60
failure = None
motion = []
try:
    while not m.finished and time.monotonic()-m.started < 120:
        m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,
                       0, timeout=10_000_000, count=100_000_000)
    assert m.finished and m.step == len(m.plan), 'title motion route incomplete'
    assert m.uc.reg_read(UC_MIPS_REG_V0) == 0
    assert not m.allocations and not m.handles and not m.audio_active and not m.gui_active
    assert m.menu_pcm_verified and m.log().count('TITLE=OPEN') == 1
    for a, b in zip(range(3), range(1,4)):
        first = Image.open(out/f'clouds-{a}.png').convert('RGB')
        second = Image.open(out/f'clouds-{b}.png').convert('RGB')
        p, q = first.load(), second.load()
        sea = sum(p[x,y] != q[x,y] for y in range(172,215) for x in range(177,302))
        sky = sum(p[x,y] != q[x,y] for y in range(60,94) for x in range(195,285))
        fixed = sum(p[x,y] != q[x,y] for y in range(272) for x in range(480)
                    if (x-240)**2+(y-136)**2 > 105**2)
        motion.append(dict(sea_changed_pixels=sea, sky_changed_pixels=sky, outside_changed_pixels=fixed))
        # The old four sprites drifted but left most of the sea/sky static.
        assert sea > 125*43//2 and sky > 90*34//2, ('main cloud layers static', motion[-1])
        assert fixed == 0, ('fixed jade/buttons moved', fixed)
except Exception as error:
    failure = str(error)
(out/'game.log').write_text(m.log(), encoding='utf-8')
report = dict(ok=failure is None, error=failure, bda_sha256=m.meta['sha256'],
              hardware_verified=False, kind='Production MIPS title; pixel motion after reveal',
              stats=m.stats(), motion=motion, snapshots=m.snapshots,
              leaked_allocations=len(m.allocations), leaked_handles=len(m.handles),
              menu_music=m.menu_pcm_verified, seconds=time.monotonic()-m.started)
(out/'verification.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
print(json.dumps({k:v for k,v in report.items() if k!='snapshots'}, indent=2), flush=True)
if failure: raise SystemExit(1)
