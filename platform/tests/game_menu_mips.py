"""Exercise all native in-game menu pages and real transactions on MIPS."""
from pathlib import Path
import argparse,base64,hashlib,json,shutil,struct,subprocess,sys,time
from gameplay_mips import Pal3Machine,ROOT
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0


class GameMenuMachine(Pal3Machine):
    def __init__(self,*args,case='full',cold_files=None,**kwargs):
        self.step=0;self.next_at=100;self.release_at=None;self.key_down=None;self.touch_down=False;self.completed=[]
        super().__init__(*args,**kwargs)
        def key(code):return ('key',code)
        def tap(x,y):return ('tap',(x,y))
        def capture(name):return ('capture',name)
        def check(index,value):return ('check',(index,value))
        self.plan=[key(36),capture('state-original'),check(1,0),key(35),capture('equipment-original'),
            key(25),key(25),key(27),key(25),capture('equipment-equipped'),('delay',40),capture('equipment-rotated'),
            tap(142,258),capture('magic-original'),tap(20,74),capture('magic-filtered'),tap(20,74),
            tap(199,258),capture('items-original'),tap(50,75),tap(180,70),capture('item-target'),
            key(25),check(12,2),capture('item-used'),
            tap(256,258),capture('sword-original'),key(25),capture('sword-materials'),
            tap(162,229),check(16,0),key(25),check(16,1)]
        self.plan += [key(35)]*50
        self.plan += [key(25),check(16,2),capture('sword-review'),key(25),check(14,1),check(15,1),
            tap(313,258),capture('formation-original'),tap(222,38),tap(312,90),capture('formation-swapped'),
            tap(390,84),tap(370,258),capture('book-opening'),('wait_book',None),capture('bestiary-original'),
            tap(300,108),check(2,2),capture('bestiary-description-focus'),
            key(27),check(28,1),capture('bestiary-description-scroll'),key(24),check(2,1),
            key(35),capture('book-turn-forward'),('wait_book',None),capture('bestiary-next'),
            key(40),capture('book-turn-back'),('wait_book',None),capture('bestiary-returned'),
            key(35),('wait_book',None),key(35),('wait_book',None),capture('bestiary-weapons-book'),
            key(35),('wait_book',None),capture('bestiary-fireball'),
            key(36),capture('book-closing'),('wait_closed',None),check(18,1),key(36),
            tap(427,258),capture('system-original'),key(25),capture('save-confirm'),key(25),check(9,1)]
        self.plan += [key(35)]*7
        self.plan += [key(25),key(25),check(9,2),key(27)]
        self.plan += [key(40)]*7
        self.plan += [key(25),key(25),check(10,1),check(11,12345)]
        self.plan += [key(35)]*7
        self.plan += [key(25),key(25),check(10,2),check(11,12352),capture('slots-restored'),
            tap(406,126),tap(454,196),capture('volume-original'),check(20,0),key(36),check(18,2),
            key(36),capture('menu-reopened'),key(36),check(18,3),key(36),key(36),check(18,4),('close',None)]
        if case=='pause':
            self.files['a:\\uicase.dat']=struct.pack('<I',4)
            self.plan=[capture('pause-menu'),tap(240,140),check(6,3),capture('pause-exit-confirm'),
                key(24),check(6,0),tap(240,109),check(0,0),('close',None)]
        elif case=='book':
            self.files['a:\\uicase.dat']=struct.pack('<I',3)
            self.plan=[key(36),tap(370,258),capture('book-opening'),('wait_book',None),capture('bestiary-original'),
                ('delay',40),capture('bestiary-model-rotated'),key(35),('delay',25),capture('book-turn-forward'),
                ('wait_book',None),capture('bestiary-next'),key(36),('delay',25),capture('book-closing'),
                ('wait_closed',None),('close',None)]
        elif case=='cold':
            self.files.update(cold_files or {});self.files['a:\\uicase.dat']=struct.pack('<I',2)
            self.plan=[key(36),tap(427,258),capture('cold-slot-first')]+[key(35)]*7+[
                capture('cold-slot-eight'),check(11,12352),check(19,50),check(20,0),key(36),('close',None)]

    def state(self):return struct.unpack('<29I',self.read(self.meta['symbols']['pal3_game_menu_state'],116))
    def event(self,code,key,*args):
        self.event_polls+=1;frame=self.stats()[2]
        if self.release_at is not None and frame>=self.release_at:
            if self.key_down is not None:self.events.append((10,self.key_down))
            if self.touch_down:self.events.append((8,0))
            self.key_down=None;self.touch_down=False;self.release_at=None
        if frame>=self.next_at and self.release_at is None and self.step<len(self.plan):
            action,value=self.plan[self.step]
            if action=='wait_book' and self.state()[26]:
                self.word(code,-1);self.word(key,-1);return 0
            if action=='wait_closed' and self.state()[0]:
                self.word(code,-1);self.word(key,-1);return 0
            if action=='key':self.events.append((9,value));self.key_down=value;self.release_at=frame+2
            elif action=='tap':self.touch_pos=value;self.events.append((11,0));self.touch_down=True;self.release_at=frame+2
            elif action=='capture':self.capture(value)
            elif action=='check':assert self.state()[value[0]]==value[1],(self.step,value,self.state(),self.log()[-1800:])
            elif action=='close':self.events.append((9,41))
            self.completed.append((action,value));self.step+=1
            self.next_at=frame+(value if action=='delay' else 4 if 27<=self.step<=77 else 7)
        event=self.events.pop(0) if self.events else (-1,-1)
        self.word(code,event[0]);self.word(key,event[1]);return 0


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--resources',type=Path,default=ROOT/'build/resources-ui3d/PAL3')
    ap.add_argument('--output-dir',type=Path,default=ROOT/'build/ui3d-final-mips')
    ap.add_argument('--case',choices=('full','book','cold','pause'),default='full')
    ap.add_argument('--bda',type=Path)
    ap.add_argument('--cold-from',type=Path)
    args=ap.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    command=[sys.executable,str(ROOT/'tools/build.py'),'--output-dir',str(out),'--no-dist']
    for source in sorted((ROOT/'src').glob('*.c')):
        if source.name not in ('main.c','platform_bbk.c'):command+=['--source',str(source)]
    command+=['--source',str(ROOT/'platform/tests/game_menu_probe.c')]
    if args.bda:
        shutil.copyfile(args.bda,out/'H1PAL3.bda')
        shutil.copyfile(args.bda.with_suffix('.build.json'),out/'H1PAL3.build.json')
    else:subprocess.run(command,check=True)
    cold_files={}
    if args.case=='cold':
        if not args.cold_from:ap.error('--case cold requires --cold-from')
        cold_files={name:base64.b64decode(data) for name,data in json.loads(args.cold_from.read_text(encoding='utf-8')).items()}
    m=GameMenuMachine(out/'H1PAL3.bda',args.resources,out,'fixture',4000,case=args.case,cold_files=cold_files)
    failure=None;last=0
    try:
        while not m.finished and time.monotonic()-m.started<900:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
            if time.monotonic()-last>30:
                last=time.monotonic();print(json.dumps(dict(seconds=round(last-m.started,1),frames=m.stats()[2],step=m.step)),flush=True)
        assert m.finished,'UI fixture timed out'
        result=struct.unpack('<I',m.read(m.meta['symbols']['pal3_game_menu_result'],4))[0]
        assert result==0x600d,(result,m.state(),m.log()[-2200:])
        assert m.step==len(m.plan)
        assert m.uc.reg_read(UC_MIPS_REG_V0)==0
        assert not m.handles and not m.allocations and not m.gui_active
        assert not m.audio_active and not m.audio_initialized and not m.audio_queue
        assert 'GAME_UI=ART_LOAD_FAILED' not in m.log(),m.log()[-2000:]
        assert not [p for p in m.missing if '\\ui\\game\\' in p.lower()],m.missing
        if args.case not in ('book','pause'):
            assert m.files['a:\\pal3s000.dat']!=m.files['a:\\pal3s007.dat'],'Numbered saves aliased'
            assert 'a:\\pal3save.dat' in m.files,'Latest-save compatibility entry missing'
        assert struct.unpack_from('<HH',m.files['a:\\pal3cfg.dat'],4)==(2,36)
        for slot,money in (() if args.case in ('book','pause') else ((0,12345),(7,12352))):
            data=m.files[f'a:\\pal3p{slot:03d}.dat']
            assert len(data)==2624 and data[:4]==b'P3P1'
            assert struct.unpack_from('<I',data,12)[0]==money
            import zlib
            checksum=struct.unpack_from('<I',data,28)[0]
            assert zlib.crc32(data[:28]+bytes(4)+data[32:])==checksum
            assert len(set(struct.unpack_from('<1296H',data,32)))>20,'Preview is blank'
        assert 'UI_MODEL=MISSING' not in m.log(),m.log()[-2000:]
        from PIL import Image,ImageChops
        if args.case=='full':
            before=Image.open(out/'equipment-equipped.png').crop((388,90,440,142))
            after=Image.open(out/'equipment-rotated.png').crop((388,90,440,142))
            assert ImageChops.difference(before,after).getbbox(),'Equipment model did not rotate'
        if args.case=='book':
            before=Image.open(out/'bestiary-original.png').crop((148,46,244,142))
            after=Image.open(out/'bestiary-model-rotated.png').crop((148,46,244,142))
            assert ImageChops.difference(before,after).getbbox(),'Bestiary model did not animate/rotate'
    except Exception as error:failure=str(error)
    (out/'game.log').write_text(m.log(),encoding='utf-8')
    with (args.resources/'PAL3.PAK').open('rb') as stream:bundle_hash=hashlib.file_digest(stream,'sha256').hexdigest()
    report=dict(ok=failure is None,error=failure,sha256=m.meta['sha256'],bundle_sha256=bundle_hash,
        manifest_sha256=hashlib.sha256((args.resources/'manifest.p3m').read_bytes()).hexdigest(),
        kind='Production native UI and real game mutations, with modeled H1 input; seeded five-party fixture',
        hardware_verified=False,natural_playthrough=False,case=args.case,stats=m.stats(),state=m.state(),
        actions=m.completed,snapshots=m.snapshots,seconds=round(time.monotonic()-m.started,2),
        save_files={n:hashlib.sha256(data).hexdigest() for n,data in m.files.items() if n.endswith('.dat')},
        leaked_allocations=len(m.allocations),leaked_handles=len(m.handles))
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    if args.case=='full':
        (out/'modeled-user-files.json').write_text(json.dumps({n:base64.b64encode(data).decode('ascii') for n,data in m.files.items() if n.endswith('.dat')},indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:report[k] for k in ('ok','error','seconds','stats')},ensure_ascii=False),flush=True)
    for _,_,stream in m.handles.values():stream.close()
    if failure:raise SystemExit(1)


if __name__=='__main__':main()
