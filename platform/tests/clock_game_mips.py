"""Run the complete clock-enabled game with modeled JZ4740 registers.

The actual clock code executes; this proves integration/cleanup, not physical
MHz, board stability, USB recovery or performance.
"""
import json,os,runpy,struct,sys
from pathlib import Path
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE));os.environ['PAL3_MXU_MODEL']='native'
import scenarios_mips as scenarios
from clock_control_mips import BASE
from unicorn import UC_HOOK_MEM_READ,UC_HOOK_MEM_WRITE,UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_CP0_STATUS
Original=scenarios.ScenarioMachine

class ClockRegisterModel:
    def __init__(self,*args,**kwargs):
        super().__init__(*args,**kwargs)
        self.clock_regs=dict(BASE);self.clock_pending=False;self.clock_polls=0;self.clock_writes=[]
        self.initial_cp0=self.uc.reg_read(UC_MIPS_REG_CP0_STATUS)
        self.map_dimensions=[]
        for a in (0x10000000,0x13010000,0x13050000):self.uc.mem_map(a,4096)
        for a,v in self.clock_regs.items():self.write(a,struct.pack('<I',v))
        self.uc.hook_add(UC_HOOK_MEM_READ,self.clock_read,begin=0x10000000,end=0x13050fff)
        self.uc.hook_add(UC_HOOK_MEM_WRITE,self.clock_write,begin=0x10000000,end=0x13050fff)
        for name in ('pal3_draw_map','pal3_draw_map_subset'):
            if name in self.meta['symbols']:
                a=self.meta['symbols'][name]
                self.uc.hook_add(UC_HOOK_CODE,self.map_draw,begin=a,end=a)
    def map_draw(self,*args):
        s=self.meta['symbols']
        w=struct.unpack('<I',self.read(s['pal3_view_width'],4))[0]
        h=struct.unpack('<I',self.read(s['pal3_view_height'],4))[0]
        self.map_dimensions.append((w,h,bool({2,35}&self.physical_keys)))
    def clock_read(self,uc,access,address,size,value,data):
        a=address&0x1fffffff
        if a==0x10000010 and self.clock_pending:
            self.clock_polls+=1
            if self.clock_polls>=4:self.clock_regs[a]|=0x400;self.clock_pending=False
        if a in self.clock_regs:self.write(a,int(self.clock_regs[a]).to_bytes(size,'little'))
    def clock_write(self,uc,access,address,size,value,data):
        a=address&0x1fffffff;self.clock_writes.append((a,size,value));r=self.clock_regs
        assert a in (0x10000000,0x10000010,0x10000020,0x10000064,0x10000068,0x1000006c,
            0x13010088,0x1301008c,0x13050030,0x13050034,0x13050040,0x13050050),hex(a)
        assert size==(2 if a in (0x13010088,0x1301008c) else 4)
        if a==0x13050030 and value&16:r[0x13050034]|=1;value&=~8
        if a in (0x10000064,0x10000068,0x1000006c):assert r[0x10000020]&0x4480==0x4480
        if a==0x10000010:
            assert not self.audio_active and not self.audio_queue,'PLL changed with PCM running/queued'
            assert value&0x300==0x100
            mhz=12*((value>>23)+2)/(((value>>18)&31)+2)
            assert mhz in (336,384,408)
            c=r[0x10000000];divs=(1,2,3,4,6,8,12,16,24,32)
            assert max(mhz/divs[(c>>s)&15] for s in (4,8,12))<=112
            assert mhz/(r[0x10000068]+1)<=24 and mhz/(r[0x1000006c]+1)<=48
            if (value^r[a])&0xfffffb00:
                assert value&255==255 and r[0x10000020]&0x60==0x60
                self.clock_pending=True;self.clock_polls=0
            else:value|=r[a]&0x400
        r[a]=value

class ClockMachine(ClockRegisterModel,Original):
    instance=None
    def __init__(self,*args,**kwargs):
        super().__init__(*args,**kwargs);ClockMachine.instance=self
        # This clock-backend integration probe explicitly opts in; the game
        # default is off and must not be changed to satisfy the probe.
        from clock_settings_mips import config_file,config_path
        self.files[config_path()]=config_file(2)

def main():
    scenarios.ScenarioMachine=ClockMachine
    if '--scenario' in sys.argv:
        sys.argv.remove('--scenario')
        scenarios.main()
    else:
        runpy.run_path(str(HERE/'actor_lod_mips.py'),run_name='__main__')
    m=ClockMachine.instance
    values=list(struct.unpack('<52I',m.read(m.meta['symbols']['h1_clock_stats'],208)))
    assert values[0]==0x48434c4b and values[1]==408 and values[2]==2 and values[3]==0,values
    assert values[8:19]==values[41:52],values
    assert m.uc.reg_read(UC_MIPS_REG_CP0_STATUS)==m.initial_cp0
    assert not m.audio_active and not m.audio_queue and not m.allocations and not m.handles
    result=dict(ok=True,scope='full normal game with register model, not physical clock/stability/FPS',
        bda_sha256=m.meta['sha256'],clock_stats=values,mmio_writes=m.clock_writes,
        native_pcm_quiescent_during_both_transitions=True,all_saved_clock_registers_restored=True,
        map_sample_dimensions=sorted({(w,h) for w,h,moving in m.map_dimensions}),
        moving_map_draws=sum(moving for w,h,moving in m.map_dimensions))
    if 'PAL3_NATIVE_SCENE=1' in m.meta['defines']:
        # Fully opaque modal pages correctly bypass world rendering.
        if result['map_sample_dimensions']:assert result['map_sample_dimensions']==[(480,272)],result
        if '--moving' in sys.argv:assert result['moving_map_draws']>0,result
    (m.out/'clock-verification.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps({k:v for k,v in result.items() if k!='mmio_writes'}),flush=True)

if __name__=='__main__':main()
