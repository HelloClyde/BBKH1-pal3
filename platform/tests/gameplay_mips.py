"""Run the complete PAL3 MIPS BDA with disk-streamed, read-only source resources."""
from pathlib import Path
import argparse
import io
import json
import hashlib
import struct
import sys
import time
ROOT=Path(__file__).resolve().parents[2]
WORK=ROOT
sys.path.insert(0,str(WORK/'tests'))
from mips_smoke import Machine
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_RA,UC_MIPS_REG_V0,UC_MIPS_REG_SP
from PIL import Image
PREFIX='A:\\应用\\数据\\游戏\\PAL3\\'

class Pal3Machine(Machine):
    def fseek(self,handle,off,origin,*args):
        # Match the physical H1 filesystem, rather than BytesIO's sparse-file
        # behavior. A first save must extend a gap with writes, not seeks.
        stream=self.handles[handle][2];current=stream.tell()
        end=stream.seek(0,2);stream.seek(current)
        signed=off-0x100000000 if off&0x80000000 else off
        target=signed+(current if origin==1 else end if origin==2 else 0)
        if origin not in (0,1,2) or target<0 or target>end:return -1
        return super().fseek(handle,off,origin,*args)
    def __init__(self,bda,resources,out,mode,limit,touch_menu=False,complete_opening=False,clock_step=5,keyboard_menu=False):
        self.meta=json.loads(bda.with_suffix('.build.json').read_text(encoding='utf-8'))
        self.resources=resources.resolve();self.out=out;self.mode=mode;self.limit=limit
        # Keep modeled heap allocations out of the LCD framebuffer at 0x82000000.
        self.free_blocks=[(0x81000000,0x00f00000),(0x82100000,0x01700000)];self.allocated_sizes={}
        self.missing=[];self.opened_paths=[];self.snapshots=[];self.last_frame=-1
        self.enter_start=None;self.key_release=None;self.confirm_at=0;self.touch_pos=(240,136)
        self.started=time.monotonic();self.game_first_frame=None;self.stop_injected=False
        self.touch_menu=touch_menu;self.keyboard_menu=keyboard_menu;self.menu_frame=None;self.dialog_count=0
        self.complete_opening=complete_opening
        self.clock_step=clock_step;self.event_polls=0
        super().__init__(bda,files={},path=None)
        self.word(0x800026c0,0x80001b00)
        self.write(0x80001b00,struct.pack('<6I',0x27bdffa8,0xafbf0050,0,0,0x00a0b821,0x0080b021))
        self.callbacks[0x80001b00]=self.touch
    def dispatch(self,uc,addr,size,data):
        callback=self.callbacks.get(addr)
        super().dispatch(uc,addr,size,data)
        if callback and uc.reg_read(UC_MIPS_REG_PC)==addr:
            # The synthetic service stub is just JR RA / NOP. Commit its
            # return with the modeled service, so a host timeout after fopen
            # cannot resume at the stub and repeat an already completed I/O.
            uc.reg_write(UC_MIPS_REG_PC,uc.reg_read(UC_MIPS_REG_RA))
    def touch(self,x,y,*args):
        self.write(x,struct.pack('<H',self.touch_pos[0]));self.write(y,struct.pack('<H',self.touch_pos[1]))
        self.uc.reg_write(UC_MIPS_REG_PC,self.uc.reg_read(UC_MIPS_REG_RA));return 0
    def alloc(self,size,*args):
        size=(size+15)&~15
        for i,(base,count) in enumerate(self.free_blocks):
            if count>=size:
                if count==size:self.free_blocks.pop(i)
                else:self.free_blocks[i]=(base+size,count-size)
                self.allocations.add(base);self.allocated_sizes[base]=size;return base
        return 0
    def free(self,p,*args):
        assert p in self.allocations,hex(p)
        self.allocations.remove(p);self.free_blocks.append((p,self.allocated_sizes.pop(p)))
        merged=[]
        for base,size in sorted(self.free_blocks):
            if merged and merged[-1][0]+merged[-1][1]==base:
                old,count=merged[-1];merged[-1]=(old,count+size)
            else:merged.append((base,size))
        self.free_blocks=merged;return 0
    def fopen(self,path,mode,*args):
        name=self.string(path);mode=self.string(mode);key=name.lower();stream=None
        writable=any(c in mode for c in 'wa+')
        if key in self.files:
            stream=io.BytesIO(b'' if 'w' in mode else self.files[key])
        elif name.lower().startswith(PREFIX.lower()):
            relative=name[len(PREFIX):].replace('\\','/')
            target=(self.resources/relative).resolve()
            assert target.is_relative_to(self.resources)
            if target.is_file() and not writable:stream=target.open('rb')
            elif target.is_file() and writable and 'w' not in mode:stream=io.BytesIO(target.read_bytes())
        if stream is None and ('w' in mode or 'a' in mode):stream=io.BytesIO()
        if stream is None:
            if name not in self.missing:self.missing.append(name)
            return 0
        if 'a' in mode:stream.seek(0,2)
        h=self.next_handle;self.next_handle+=1;self.handles[h]=(key,mode,stream)
        self.opened_paths.append(name);return h
    def fclose(self,handle,*args):
        key,mode,stream=self.handles.pop(handle)
        if any(c in mode for c in 'wa+'):self.files[key]=stream.getvalue()
        stream.close();return 0
    def stats(self):return struct.unpack('<13I',self.read(self.meta['symbols']['h1pal3_stats'],52))
    def log_count(self):return struct.unpack('<I',self.read(self.meta['symbols']['g_log_offset'],4))[0]
    def log(self):
        count=self.log_count()
        return self.read(self.meta['symbols']['g_log_buffer'],min(count,251904)).decode('gbk',errors='replace')
    def capture(self,label):
        path=self.out/(label+'.png')
        Image.frombytes('RGB',(480,272),self.read(0x82000000,480*272*4),'raw','BGRX').save(path)
        snapshot={'name':label,'frames':self.stats()[2],'ticks':self.ticks,'path':str(path)}
        self.snapshots.append(snapshot)
        (self.out/(label+'.log')).write_text(self.log(),encoding='utf-8')
        print(json.dumps(snapshot),flush=True)
    def event(self,code,key,*args):
        self.event_polls+=1
        frame=self.stats()[2]
        if frame!=self.last_frame:
            self.last_frame=frame
            if frame==3:self.capture('title-or-error')
            if self.mode=='title' and frame>=20 and not self.stop_injected:
                self.capture('title-before-exit');self.events.append((9,41));self.stop_injected=True
            elif self.mode=='newgame':
                log=self.log()
                # Wait beyond the 300 ms release guard and its quiet polls.
                # The modeled clock stops advancing in an idle title after
                # the last clock API call, so waiting only for ticks>=300
                # injects exactly at the guard boundary and loses the press.
                if 'TITLE=OPEN' in log and 'TITLE=CHOICE=' not in log and frame>=100 and self.ticks>=300 and self.enter_start is None:
                    self.capture('title-newgame');self.events.append((9,25));self.enter_start=frame;self.key_release=frame+2
                if self.key_release is not None and frame>=self.key_release:
                    self.events.append((10,25));self.key_release=None
                if 'TITLE=CHOICE=0' in log and self.game_first_frame is None:
                    self.game_first_frame=frame;self.capture('newgame-first-frame');self.confirm_at=frame+20
                dialogs=sum(line=='SCE_DIALOG=' for line in log.splitlines())
                if dialogs>self.dialog_count:
                    self.dialog_count=dialogs;self.capture('dialog-'+str(dialogs))
                if (self.touch_menu or self.keyboard_menu) and dialogs>=3 and self.menu_frame is None and self.key_release is None:
                    self.menu_frame=frame;self.confirm_at=frame+20
                    if self.keyboard_menu:self.events.append((9,36)) # H1 SDK M
                    else:self.touch_pos=(390,20);self.events.append((11,0))
                if self.menu_frame is not None:
                    # Release M before Enter; allow quiet polls for the
                    # menu/input release guards before resuming the VM.
                    if frame==self.menu_frame+3:self.events.append((10,36) if self.keyboard_menu else (8,0))
                    menu_label='keyboard-menu' if self.keyboard_menu else 'touch-menu'
                    if frame==self.menu_frame+8:self.capture(menu_label+'-open')
                    if frame==self.menu_frame+24:self.capture(menu_label+'-after-confirm')
                movie_running=self.complete_opening and 'MOVIE_VIDEO=OPEN' in log and 'MOVIE_VIDEO=COMPLETE' not in log
                if self.game_first_frame is not None and frame>=self.confirm_at and self.key_release is None and not movie_running:
                    self.events.append((9,25));self.key_release=frame+2;self.confirm_at=frame+30
                if frame in (80,100,120,160,320):self.capture('newgame-'+str(frame))
                complete_route=self.complete_opening and 'MOVIE_VIDEO=COMPLETE' in log and dialogs>=3 and (not (self.touch_menu or self.keyboard_menu) or 'MENU=CUTSCENE_RESUME' in log)
                if (frame>=self.limit or complete_route) and not self.stop_injected:
                    self.capture('before-exit');self.events.append((9,41));self.stop_injected=True
        e=self.events.pop(0) if self.events else (-1,-1)
        self.word(code,e[0]);self.word(key,e[1]);return 0
    def clock(self,*args):
        self.ticks+=self.clock_step
        if self.audio_active and self.audio_queue and self.audio_consumes:
            if len(self.audio_observed)<128:self.audio_observed.append(self.read(self.audio_base+self.audio_cursor*2,2))
            self.audio_cursor=(self.audio_cursor+32*self.clock_step)%self.audio_samples
            self.word(0x80006108,self.audio_base+self.audio_cursor*2)
        return self.ticks

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--bda',type=Path,default=ROOT/'build/release/H1PAL3.bda')
    ap.add_argument('--resources',type=Path,default=ROOT/'build/resources-title/PAL3')
    ap.add_argument('--output-dir',type=Path,default=ROOT/'build/gameplay-mips')
    ap.add_argument('--mode',choices=('title','newgame'),default='title');ap.add_argument('--frames',type=int)
    ap.add_argument('--seconds',type=int)
    menu_input=ap.add_mutually_exclusive_group()
    menu_input.add_argument('--touch-menu',action='store_true',help='Legacy virtual-menu touch fixture')
    menu_input.add_argument('--keyboard-menu',action='store_true',help='Open pause with H1 M (SDK key 36), release it, then resume with Enter')
    ap.add_argument('--allow-degraded-movie',action='store_true',help='Only for explicit incomplete-resource fixtures')
    ap.add_argument('--complete-opening',action='store_true',help='Let all 2940 opening frames decode and pass CRC before confirming')
    ap.add_argument('--clock-step-ms',type=int,choices=(1,5),default=5,help='Modeled clock step per service call; 1 exercises idle render skipping')
    ap.add_argument('--instruction-quantum',type=int,default=100_000_000,
                    help='Optional Unicorn instruction counter; 0 uses fast translation, retaining the per-call and whole-run wall-time bounds')
    args=ap.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    data=args.bda.read_bytes();metadata=args.bda.with_suffix('.build.json').read_bytes()
    assert hashlib.sha256(data).hexdigest()==json.loads(metadata)['sha256'],'BDA/build metadata changed during snapshot'
    captured_bda=out/'H1PAL3.bda';captured_bda.write_bytes(data);captured_bda.with_suffix('.build.json').write_bytes(metadata)
    frames=args.frames or (6200 if args.complete_opening else 500 if (args.touch_menu or args.keyboard_menu) else 200)
    m=Pal3Machine(captured_bda,args.resources,out,args.mode,frames,args.touch_menu,args.complete_opening,args.clock_step_ms,keyboard_menu=args.keyboard_menu)
    failure=None;last_progress=-10.0;seconds=args.seconds or (900 if args.complete_opening else 300)
    try:
        while not m.finished and time.monotonic()-m.started<seconds:
            pc=m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020
            m.uc.emu_start(pc,0,timeout=20_000_000,count=args.instruction_quantum)
            elapsed=time.monotonic()-m.started
            if m.finished or elapsed-last_progress>=10:
                last_progress=elapsed
                print(json.dumps({'seconds':round(elapsed,1),'frames':m.stats()[2],
                                  'pc':hex(m.uc.reg_read(UC_MIPS_REG_PC)),'allocations':len(m.allocations),'files':len(m.handles)}),flush=True)
        if not m.finished:raise AssertionError('bounded MIPS run did not return')
        assert m.uc.reg_read(UC_MIPS_REG_V0)==0,m.uc.reg_read(UC_MIPS_REG_V0)
        assert m.uc.reg_read(UC_MIPS_REG_SP)==0x83aff000
        for i,reg in enumerate(m.saved_regs):assert m.uc.reg_read(reg)==0x12340000+i
        assert not m.handles and not m.allocations
        assert not m.gui_active and m.gui_opens==m.gui_closes
        assert not m.audio_active and not m.audio_initialized and not m.audio_queue
        assert 'TITLE=OPEN' in m.log(),m.log()[:1000]
        if args.mode=='newgame':assert 'TITLE=CHOICE=0' in m.log(),m.log()[-1000:]
        assert 'SCE_VM=ERROR' not in m.log() and 'SCE_ERROR_' not in m.log(),'script error'
        if args.mode=='newgame' and not args.allow_degraded_movie:
            assert 'MOVIE_VIDEO=OPEN' in m.log(),'opening movie did not open'
            assert 'MOVIE_DECODE_ERROR=' not in m.log() and 'SCE_MOVIE_DEGRADED=' not in m.log(),'opening movie decode/degradation error'
            assert 'MOVIE_VIDEO=CRC_ERROR' not in m.log(),'opening movie CRC error'
        if args.complete_opening:
            assert 'MOVIE_VIDEO=COMPLETE' in m.log(),'opening movie did not reach final CRC validation'
            assert 'MOVIE_VIDEO=SKIPPED' not in m.log(),'opening movie was skipped'
        if args.touch_menu or args.keyboard_menu:
            assert m.menu_frame is not None,'dialogues did not progress to pause menu fixture'
            assert 'MENU=CUTSCENE_OPEN' in m.log() and 'MENU=CUTSCENE_RESUME' in m.log(),'pause/resume not observed'
            if args.keyboard_menu:assert 36 not in m.physical_keys,'M was not released'
    except Exception as error:
        failure=str(error)
    m.capture('final')
    report={'ok':failure is None,'error':failure,'mode':args.mode,'kind':'full PAL3 MIPS core with modeled H1 services',
            'sha256':m.meta['sha256'],'source_resources':str(args.resources),'source_resources_modified':False,
            'stats':m.stats(),'seconds':round(time.monotonic()-m.started,2),'finished':m.finished,
            'return_code':m.uc.reg_read(UC_MIPS_REG_V0),'leaked_handles':len(m.handles),'leaked_allocations':len(m.allocations),
            'snapshots':m.snapshots,'missing_paths':m.missing,'audio_submissions':len(m.audio_submissions),
            'dialogues_observed':m.dialog_count,'menu_touch_injected':args.touch_menu and m.menu_frame is not None,
            'menu_keyboard_injected':args.keyboard_menu and m.menu_frame is not None,'hardware_verified':False}
    report['movie_degraded']='SCE_MOVIE_DEGRADED=' in m.log()
    report['movie_opened']='MOVIE_VIDEO=OPEN' in m.log()
    report['movie_skipped']='MOVIE_VIDEO=SKIPPED' in m.log()
    report['movie_complete']='MOVIE_VIDEO=COMPLETE' in m.log()
    report['diagnostic_log_truncated']=m.log_count()>=251904
    report['event_polls']=m.event_polls;report['modeled_clock_step_ms']=m.clock_step
    report['instruction_quantum']=args.instruction_quantum
    report['per_call_timeout_seconds']=20
    (out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    (out/'game.log').write_text(m.log(),encoding='utf-8')
    print(json.dumps({k:report[k] for k in ('ok','error','sha256','seconds','stats','movie_degraded','movie_complete')},ensure_ascii=False))
    for _,_,stream in m.handles.values():stream.close()
    if failure:raise SystemExit(1)
if __name__=='__main__':main()
