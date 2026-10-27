"""Drive the retail-art title through the complete production MIPS BDA.

Only H1 services and user input are modeled. Resources are read-only; save
and config writes stay inside the fixture, never in the owner's data folder.
"""
from pathlib import Path
import argparse
import base64
import hashlib
import json
import sys
import time
from gameplay_mips import Pal3Machine, ROOT
from clock_game_mips import ClockRegisterModel
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_V0


class TitleMachine(ClockRegisterModel,Pal3Machine):
    def __init__(self,*args,case='menus',saved_files=None,**kwargs):
        self.case=case;self.step=0;self.next_at=20;self.release_at=None
        self.pressed_key=None;self.pressed_touch=False;self.completed=[];self.menu_pcm_verified=False;self.menu_pcm_sha256=None
        super().__init__(*args,**kwargs)
        self.files.update(saved_files or {})
        def key(k):return ('key',k)
        def tap(x,y):return ('tap',(x,y))
        def snap(label):return ('capture',label)
        def check(needle):return ('check',needle)
        self.plan=[snap('original-home'),('music',None),tap(128,0),check('FRONTEND=HOME')]
        if case=='newgame-touch':
            self.plan += [tap(180,30),check('TITLE=CHOICE=0'),check('MOVIE_VIDEO=OPEN'),
                          snap('touch-newgame-opening'),('close',None)]
        elif case in ('load-first','load-eight'):
            slot=0 if case=='load-first' else 7
            self.plan += [tap(300,28),check('FRONTEND=LOAD'),snap('title-load-first')]
            self.plan += [key(35)]*slot
            self.plan += [snap('title-load-selected'),key(25),snap('title-load-confirm'),key(25),
                          check('TITLE_LOAD_SLOT='+str(slot)),check('TITLE_LOAD_RESULT=0'),
                          check('TITLE_LOAD_MONEY='+str(12345 if slot==0 else 12352)),('close',None)]
        elif case=='ski-ui':
            self.plan += [tap(350,140),check('FRONTEND=MINIGAMES'),key(35),key(25),
                check('FRONTEND=SKI'),snap('ski-original-clock'),('wait',30),
                snap('ski-original-clock-later'),key(36),check('FRONTEND=HOME'),
                snap('ski-return-home'),('close',None)]
        else:
            self.plan += [key(35),snap('original-load-selected'),key(40),key(27),key(25),
                check('FRONTEND=GALLERY'),snap('original-gallery'),
                key(25),check('FRONTEND=MOVIE'),snap('original-movie-replay'),key(24),
                check('FRONTEND=GALLERY'),tap(219,230),check('MOVIE_VIDEO=OPEN name=end5'),
                tap(240,136),tap(412,255),
                key(27),key(25),check('FRONTEND=CREDITS'),snap('original-credits'),
                key(27),key(37),tap(412,255),
                key(35),key(37),key(25),check('FRONTEND=MINIGAMES'),snap('original-minigames'),
                key(25),check('FRONTEND=APPRAISE'),snap('appraisal-trial'),
                key(36),check('FRONTEND=HOME'),tap(350,140),key(35),key(25),check('FRONTEND=SKI'),
                snap('ski-trial'),key(37),key(25),snap('ski-jump'),
                ('wait',60),snap('ski-turn'),key(36),check('FRONTEND=RESTORE_SCENE=0'),
                check('FRONTEND=HOME'),tap(300,28),check('FRONTEND=LOAD'),key(25),snap('empty-load-page'),
                key(24),snap('no-save-return'),
                tap(300,240)]

    def event(self,code,key,*args):
        self.event_polls+=1
        frame=self.stats()[2]
        if self.release_at is not None and frame>=self.release_at:
            if self.pressed_key is not None:self.events.append((10,self.pressed_key))
            if self.pressed_touch:self.events.append((8,0))
            self.pressed_key=None;self.pressed_touch=False;self.release_at=None
        if frame>=self.next_at and self.release_at is None and self.step<len(self.plan):
            action,value=self.plan[self.step]
            if action=='music':
                # H1 submits a persistent ring once. Initial prefill may be
                # silent at 10% volume; later PCM is written into that same
                # ring, without another descriptor submission.
                block=self.read(self.audio_base,self.audio_samples*2) if getattr(self,'audio_base',0) else b''
                if not any(block):
                    self.word(code,-1);self.word(key,-1);return 0
                self.menu_pcm_verified=True
                self.menu_pcm_sha256=hashlib.sha256(block).hexdigest()
                (self.out/'title-menu-pcm-before-submenus.raw').write_bytes(block)
            if action=='key':
                self.events.append((9,value));self.pressed_key=value;self.release_at=frame+2
            elif action=='tap':
                self.touch_pos=value;self.events.append((11,0));self.pressed_touch=True;self.release_at=frame+2
            elif action=='capture':
                self.capture(value)
                if value=='original-home':
                    # No map, combat database or actor may be read before home.
                    assert not any('\\scene\\' in p.lower() or '\\combat\\' in p.lower() or '\\role\\' in p.lower() for p in self.opened_paths),self.opened_paths
            elif action=='close':self.events.append((9,41))
            elif action=='check':
                # Compare against the actual log. Movie filenames are emitted
                # as a separate diagnostic line, not patched into VM state.
                if value=='MOVIE_VIDEO=OPEN name=end5':
                    assert 'end5' in self.log().splitlines(),self.log()[-1500:]
                else:assert value in self.log(),(value,self.log()[-1500:])
            self.completed.append((action,value))
            self.step+=1;self.next_at=frame+(value if action=='wait' else 12)
        e=self.events.pop(0) if self.events else (-1,-1)
        self.word(code,e[0]);self.word(key,e[1]);return 0


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--bda',type=Path,default=ROOT/'build/title-release/H1PAL3.bda')
    ap.add_argument('--resources',type=Path,default=ROOT/'build/resources-title/PAL3')
    ap.add_argument('--output-dir',type=Path,default=ROOT/'build/title-mips')
    ap.add_argument('--case',choices=('menus','ski-ui','newgame-touch','load-first','load-eight'),default='menus')
    ap.add_argument('--save-fixture',type=Path)
    args=ap.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    saved_files={}
    if args.case in ('load-first','load-eight'):
        if not args.save_fixture:ap.error('Named-slot title tests require --save-fixture')
        saved_files={name:base64.b64decode(data) for name,data in json.loads(args.save_fixture.read_text(encoding='utf-8')).items()}
    m=TitleMachine(args.bda,args.resources,out,'fixture',1400,case=args.case,saved_files=saved_files)
    failure=None
    try:
        while not m.finished and time.monotonic()-m.started<360:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,
                          0,timeout=10_000_000,count=100_000_000)
        assert m.finished,'title fixture timed out'
        assert m.step==len(m.plan),(m.step,len(m.plan))
        assert m.uc.reg_read(UC_MIPS_REG_V0)==0,m.log()[-2000:]
        assert not m.allocations and not m.handles and not m.gui_active
        assert not m.audio_active and not m.audio_initialized and not m.audio_queue
        assert 'FRONTEND=ART_LOAD_FAILED' not in m.log(),m.log()[-2000:]
        assert 'SCE_VM=ERROR' not in m.log(),m.log()[-2000:]
        assert m.stats()[9]<32*1024*1024
        assert 'PI01' in m.log().splitlines(),m.log()[:1000]
        assert len(m.audio_submissions)>0
        assert m.menu_pcm_sha256,'PI01 did not produce non-silent PCM in the playing ring'
        assert m.menu_pcm_verified,'Title-only PI01 PCM was not verified before any submenu/movie'
        assert 'AUDIO_MUSIC=PLAY' in m.log(),m.log()[:1000]
        if args.case=='menus':
            assert m.log().count('TITLE=OPEN')==1
            assert 'FRONTEND=APPRAISE' in m.log() and 'FRONTEND=SKI' in m.log()
            assert 'TITLE=CHOICE=4' in m.log()
            assert 'TITLE=CHOICE=1' not in m.log(),'Empty load page started a game'
        if args.case in ('load-first','load-eight'):
            slot=0 if args.case=='load-first' else 7
            assert f'a:\\pal3s{slot:03d}.dat' in [p.lower() for p in m.opened_paths]
        # Existing optional AUTOTEST/config/save probes are expected to miss.
        assert not [p for p in m.missing if 'ui\\title\\' in p.lower()],m.missing
    except Exception as error:failure=str(error)
    (out/'game.log').write_text(m.log(),encoding='utf-8')
    with (args.resources/'PAL3.PAK').open('rb') as stream:
        bundle_hash=hashlib.file_digest(stream,'sha256').hexdigest()
    report=dict(ok=failure is None,error=failure,case=args.case,sha256=m.meta['sha256'],
        bundle_sha256=bundle_hash,manifest_sha256=hashlib.sha256((args.resources/'manifest.p3m').read_bytes()).hexdigest(),
        hardware_verified=False,kind='production MIPS frontend; modeled H1 physical input and touch',
        stats=m.stats(),actions=m.completed,snapshots=m.snapshots,
        seconds=round(time.monotonic()-m.started,2),event_polls=m.event_polls,
        leaked_allocations=len(m.allocations),leaked_handles=len(m.handles),
        audio_submissions=len(m.audio_submissions),menu_music=dict(track='PI01',non_silent_pcm_before_submenus=m.menu_pcm_verified,
            playing_ring_sha256=m.menu_pcm_sha256))
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:report[k] for k in ('ok','error','case','seconds','stats')},ensure_ascii=False),flush=True)
    for _,_,stream in m.handles.values():stream.close()
    if failure:raise SystemExit(1)


if __name__=='__main__':main()
