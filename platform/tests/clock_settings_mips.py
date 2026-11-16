"""Verify restart-only clock settings in the complete ordinary game BDA.

All file writes and clock/LCD registers are modeled locally. This is not a
physical-device reboot, clock stability, audio playback or FPS test.
"""
from pathlib import Path
import argparse,json,struct,time,zlib,sys
from gameplay_mips import Pal3Machine,ROOT,PREFIX
from clock_game_mips import ClockRegisterModel,BASE
from lcd565_game_mips import Lcd565Model
from resource_drive_mips import DriveMachine
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0,UC_MIPS_REG_CP0_STATUS
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pack_autotest import encode_autotest

def config_file(level=None):
    payload=struct.pack('<6I',0,160,1,0,10,37)
    version=2
    if level is not None:
        version=3;payload+=struct.pack('<I',level)
    return struct.pack('<4sHHI',b'P3G\0',version,len(payload)+12,zlib.crc32(payload))+payload

def config_path(drive='A'):
    return (drive+PREFIX[1:]+'PAL3CFG.DAT').lower()

class ClockSettingsMachine(Lcd565Model,DriveMachine):
    def __init__(self,bda,resources,out,case,config,drive='A',legacy=None):
        self.case=case;self.release=None;self.release_key=None
        self.launch_writes=None;self.yield_frame=25;self.last_yield=time.monotonic()
        self.observations=[]
        super().__init__(bda,resources,out,drive,'title')
        self.config_key=config_path(drive)
        if config is not None:self.files[self.config_key]=config
        if legacy is not None:self.files['a:\\pal3cfg.dat']=legacy
        if case!='menu':
            self.files[(drive+PREFIX[1:]+'AUTOTEST.P3T').lower()]=encode_autotest(dict(scene='M01',subscene='1',procedure_id=0))
    def clock_write_count(self):
        return sum(address<0x13050000 for address,_,_ in self.clock_writes)
    def log(self):
        return self.read(self.meta['symbols']['g_log_buffer'],min(self.log_count(),251904)).decode('utf8',errors='replace')
    def dispatch(self,uc,address,size,data):
        callback=self.callbacks.get(address);super().dispatch(uc,address,size,data)
        if callback and (self.stats()[2]>=self.yield_frame or time.monotonic()-self.last_yield>8):
            self.yield_frame=self.stats()[2]+25;self.last_yield=time.monotonic();uc.emu_stop()
    def tap(self,x,y,frame):
        self.touch_pos=(x,y);self.events.append((11,0));self.release=frame+3;self.release_key=None
    def press(self,key,frame):
        self.events.append((9,key));self.release=frame+3;self.release_key=key
    def event(self,code,key,*args):
        frame=self.stats()[2]
        if frame!=self.last_frame:
            self.last_frame=frame
            if frame==10:self.launch_writes=self.clock_write_count()
            if self.release is not None and frame>=self.release:
                self.events.append((8,0) if self.release_key is None else (10,self.release_key));self.release=None
            if self.case=='menu':
                if frame==80:self.tap(300,28,frame)
                if frame==110:self.tap(252,217,frame)  # Explicitly select 384.
                if frame==125:self.press(35,frame)  # Right: 384 -> 408
                if frame==140:self.press(25,frame)  # Z: 408 -> off
                if frame==155:self.press(40,frame)  # Left: off -> 408
                if frame==170:self.tap(182,217,frame)
                if frame in (120,135,150,165,180):
                    expected={120:1,135:2,150:0,165:2,180:0}[frame]
                    stored=self.files[self.config_key]
                    assert len(stored)==40 and struct.unpack_from('<I',stored,36)[0]==expected
                    assert zlib.crc32(stored[12:])==struct.unpack_from('<I',stored,8)[0]
                    assert struct.unpack_from('<2I',stored,28)==(10,37),'old volumes changed'
                    assert self.clock_write_count()==self.launch_writes,'settings retuned the active clock'
                    self.observations.append(dict(frame=frame,level=expected,clock_writes=self.clock_write_count()))
                    if frame in (120,180):self.capture('clock-level-'+str(expected)+'-'+str(frame))
            if frame>=(210 if self.case=='menu' else 50) and not self.stop_injected:
                self.capture('before-exit');self.events.append((9,41));self.stop_injected=True
        event=self.events.pop(0) if self.events else (-1,-1)
        self.word(code,event[0]);self.word(key,event[1]);return 0

def run_case(bda,resources,out,case,config,expected_mhz,drive='A',legacy=None):
    out.mkdir(parents=True,exist_ok=True);m=ClockSettingsMachine(bda,resources,out,case,config,drive,legacy)
    error=None
    try:
        while not m.finished and time.monotonic()-m.started<240:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=0,count=0)
        assert m.finished and m.uc.reg_read(UC_MIPS_REG_V0)==0,'ordinary BDA did not exit cleanly'
        assert not m.allocations and not m.handles and not m.audio_active and not m.audio_queue
        values=list(struct.unpack('<52I',m.read(m.meta['symbols']['h1_clock_stats'],208)))
        assert f'CPU_CLOCK_REQUEST_MHZ={expected_mhz}' in m.log()
        if expected_mhz==336:
            assert values==[0]*52,'off took clock ownership'
            assert not any(a in BASE and a<0x13050000 for a,_,_ in m.clock_writes),'off wrote clock/SDRAM registers'
        else:
            assert values[1]==expected_mhz and values[2]==2 and values[3]==0
            assert values[8:19]==values[41:52]
        assert m.uc.reg_read(UC_MIPS_REG_CP0_STATUS)==m.initial_cp0
        assert all(m.clock_regs[a]==v for a,v in m.lcd_original.items())
        assert struct.unpack('<I',m.read(m.lcd_depth,4))[0]==m.lcd_initial_depth
        assert struct.unpack('<I',m.read(m.lcd_descriptor+12,4))[0]==m.lcd_command
        if case!='menu':assert m.lcd_16_reads>0,'field scene did not exercise the native display'
        if case=='menu':assert len(m.observations)==5
        if config is None and case!='menu':assert m.config_key not in m.files,'missing config recreated implicitly'
        if legacy is not None:assert m.files['a:\\pal3cfg.dat']==legacy,'legacy config was overwritten'
        else:assert 'a:\\pal3cfg.dat' not in m.files,'new root config created'
        other=config_path('B' if drive=='A' else 'A')
        assert other not in m.files,'config mixed drives'
    except Exception as exc:error=repr(exc)
    report=dict(ok=error is None,error=error,case=case,expected_mhz=expected_mhz,hardware_verified=False,
        bda_sha256=m.meta['sha256'],frames=m.stats()[2],observations=m.observations,
        resource_drive=drive,config_path=m.config_key,legacy_unchanged=legacy is not None,
        clock_stats=list(struct.unpack('<52I',m.read(m.meta['symbols']['h1_clock_stats'],208))),
        leaks=dict(handles=len(m.handles),allocations=len(m.allocations)),mmio_writes=m.clock_writes)
    (out/'verification.json').write_text(json.dumps(report,indent=2),encoding='utf8')
    (out/'game.log').write_text(m.log(),encoding='utf8')
    print(json.dumps({k:v for k,v in report.items() if k not in ('mmio_writes','clock_stats')}),flush=True)
    if error:raise AssertionError(error)
    return m.files.get(m.config_key)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bda',type=Path,required=True);parser.add_argument('--resources',type=Path,required=True)
    parser.add_argument('--output-dir',type=Path,default=ROOT/'build/clock-settings-model')
    args=parser.parse_args();out=args.output_dir
    run_case(args.bda,args.resources,out/'menu-a','menu',None,336,drive='A',legacy=config_file(2))
    run_case(args.bda,args.resources,out/'menu-b','menu',None,336,drive='B',legacy=config_file())
    run_case(args.bda,args.resources,out/'384-a','384',config_file(1),384,drive='A')
    run_case(args.bda,args.resources,out/'408-b','408',config_file(2),408,drive='B')
    run_case(args.bda,args.resources,out/'deleted-b','deleted',None,336,drive='B',legacy=config_file(2))
    run_case(args.bda,args.resources,out/'fresh-a','fresh',None,336,drive='A')
    (out/'verification.json').write_text(json.dumps(dict(ok=True,hardware_verified=False,
        cases=['menu-a','menu-b','384-a','408-b','deleted-b','fresh-a'],scope='ordinary BDA A/B config storage/UI/clock/LCD model; not physical stability'),indent=2),encoding='utf8')

if __name__=='__main__':main()
