"""Validate actual H1 MIPS platform code, independently of gameplay completion."""
from pathlib import Path
import json
import struct
import subprocess
import sys
ROOT=Path(__file__).resolve().parents[2]
WORK=ROOT
sys.path.insert(0,str(WORK/'tests'))
from mips_smoke import Machine
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_RA, UC_MIPS_REG_V0

class ProbeMachine(Machine):
    def __init__(self,bda):
        super().__init__(bda,files={'A:\\应用\\数据\\游戏\\PAL3\\probe.bin':b'PAL3'},path=None)
        self.physical_keys={37,25}
        self.events=[(9,35),(10,35),(11,0),(12,0),(8,0)]
        self.word(0x800026c0,0x80001b00)
        self.write(0x80001b00,struct.pack('<6I',0x27bdffa8,0xafbf0050,0,0,0x00a0b821,0x0080b021))
        self.callbacks[0x80001b00]=self.touch
    def touch(self,x,y,*args):
        self.write(x,struct.pack('<H',240));self.write(y,struct.pack('<H',136))
        self.uc.reg_write(UC_MIPS_REG_PC,self.uc.reg_read(UC_MIPS_REG_RA))
        return 0

def main():
    out=ROOT/'build/platform-probe'
    subprocess.run([sys.executable,str(ROOT/'tools/build.py'),'--source',str(Path(__file__).with_name('probe.c')),
                    '--output-dir',str(out),'--no-dist'],check=True)
    bda=out/'H1PAL3.bda';meta=json.loads(bda.with_suffix('.build.json').read_text(encoding='utf-8'))
    m=ProbeMachine(bda)
    m.uc.emu_start(0x83c00020,0,timeout=60_000_000,count=100_000_000)
    result=struct.unpack('<I',m.read(meta['symbols']['h1pal3_probe_result'],4))[0]
    assert m.finished and result==0x600d,(m.finished,result,hex(m.uc.reg_read(UC_MIPS_REG_PC)))
    assert not m.allocations and not m.handles
    assert not m.gui_active and m.gui_opens==m.gui_closes==1
    assert not m.audio_active and not m.audio_initialized and not m.audio_queue
    assert m.system_volume==37 and all(value==37 for value in m.volume_changes)
    assert m.files['A:\\应用\\数据\\游戏\\PAL3\\probe-save.bin']==b'SAVE'
    actual=struct.unpack('<'+'I'*(480*272),m.read(0x82000000,480*272*4))
    for y in range(272):
        for x in range(480):
            p=(y*480+x)&65535
            if y==20 and x==100:p^=65535
            r=p>>11;g=(p>>5)&63;b=p&31
            color=(((r<<3)|(r>>2))<<16)|(((g<<2)|(g>>4))<<8)|(b<<3)|(b>>2)
            assert actual[y*480+x]==color,(x,y,actual[y*480+x],color)
    report={'ok':True,'kind':'actual MIPS code with modeled H1 services','sha256':meta['sha256'],
            'pixels_checked':480*272,'native_resolution':[480,272],'portrait_rotation':False,'duplicate_present_elided':True,
            'key_and_touch_translation':True,'native_resource_path_and_file_io':True,
            '11025_to_32000_pcm_ring':True,'cleanup_handles':len(m.handles),'cleanup_allocations':len(m.allocations),
            'hardware_verified':False}
    (out/'verification.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
if __name__=='__main__':main()
