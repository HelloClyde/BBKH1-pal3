"""Actual 16-bit LCD exercise in the complete ordinary PAL3 MIPS game.

Models the existing PS1 backend's display registers and descriptor. Interprets
the active hardware format for every compared frame; never physical FPS proof.
"""
from pathlib import Path
from array import array
import json,struct
from PIL import Image
from unicorn import UC_HOOK_MEM_WRITE
from unicorn.mips_const import UC_MIPS_REG_CP0_STATUS
import lossless_scene_mips as scene

class Lcd565Model:
    def __init__(self,*args,**kwargs):
        super().__init__(*args,**kwargs)
        self.lcd565_enabled='PAL3_LCD565_PRESENT=1' in self.meta['defines']
        self.lcd_descriptor=0x00800000;self.lcd_depth=0x003f240c
        self.lcd_initial_depth=32;self.lcd_command=0xc0000000|480*272
        self.lcd_writes=[];self.lcd_16_reads=0;self.lcd_32_reads=0
        self.clock_regs.update({0x13050000:0x980,0x13050030:0x20000c0d,0x13050034:0xb0,
                                0x13050040:self.lcd_descriptor,0x13050050:0})
        self.lcd_original={a:self.clock_regs[a] for a in (0x13050030,0x13050040,0x13050050)}
        for a,v in self.clock_regs.items():self.word(a,v)
        self.word(0x803f2404,480);self.word(0x803f2408,272);self.word(self.lcd_depth,self.lcd_initial_depth)
        self.word(self.lcd_descriptor,self.lcd_descriptor);self.word(self.lcd_descriptor+4,0x02000000)
        self.word(self.lcd_descriptor+8,0xbeafbeaf);self.word(self.lcd_descriptor+12,self.lcd_command)
        for a in (self.lcd_depth,self.lcd_descriptor+12):
            self.uc.hook_add(UC_HOOK_MEM_WRITE,self.lcd_format_write,begin=a,end=a+3)
        self.lcd_lookup=array('I',((((c>>11)<<3|(c>>11)>>2)<<16)|(((((c>>5)&63)<<2)|(((c>>5)&63)>>4))<<8)|(c&31)<<3|((c&31)>>2) for c in range(65536)))
    def lcd_format_write(self,uc,access,address,size,value,data):
        assert size==4;self.lcd_writes.append((address,size,value))
        if address==self.lcd_depth:assert value in (16,self.lcd_initial_depth)
        else:assert value in (self.lcd_command,(self.lcd_command&0xff000000)|480*272//2)
    def clock_write(self,uc,access,address,size,value,data):
        a=address&0x1fffffff
        if a==0x10000010 and self.lcd565_enabled:
            assert struct.unpack('<I',self.read(self.lcd_depth,4))[0]==self.lcd_initial_depth,'PLL change while LCD is RGB565'
            pointer=self.meta['symbols']['h1_lcd565_stats']
            assert struct.unpack('<I',self.read(pointer+4,4))[0]==0,'PLL change while LCD ownership remains'
        super().clock_write(uc,access,address,size,value,data)
        if a==0x13050030 and not value&(8|16):self.clock_regs[0x13050034]|=128
    def display_rgb888(self):
        depth=struct.unpack('<I',self.read(self.lcd_depth,4))[0]
        source,command=struct.unpack('<I',self.read(self.lcd_descriptor+4,4))[0],struct.unpack('<I',self.read(self.lcd_descriptor+12,4))[0]
        assert source==0x02000000 and self.clock_regs[0x13050040]==self.lcd_descriptor
        if depth==16:
            assert self.clock_regs[0x13050030]&31==12 and command==(self.lcd_command&0xff000000)|480*272//2
            self.lcd_16_reads+=1
            return array('I',(self.lcd_lookup[c] for c in array('H',self.read(source,480*272*2)))).tobytes()
        assert depth==self.lcd_initial_depth and self.clock_regs[0x13050030]&31==13 and command==self.lcd_command
        self.lcd_32_reads+=1;return self.read(source,480*272*4)
    def capture(self,label):
        path=self.out/(label+'.png');Image.frombytes('RGB',(480,272),self.display_rgb888(),'raw','BGRX').save(path)
        item={'name':label,'frames':self.stats()[2],'ticks':self.ticks,'path':str(path)}
        self.snapshots.append(item);(self.out/(label+'.log')).write_text(self.log(),encoding='utf8')
        print(json.dumps(item),flush=True)
    def verify_display_restored(self):
        assert self.uc.reg_read(UC_MIPS_REG_CP0_STATUS)==self.initial_cp0
        clock=struct.unpack('<52I',self.read(self.meta['symbols']['h1_clock_stats'],208))
        if clock[2]==0:
            assert not any(clock),'unused clock backend has state'
            assert not any(a in (0x10000000,0x10000010,0x10000064,0x10000068,0x1000006c)
                           for a,_,_ in self.clock_writes),'off retuned CPU/SDRAM'
        else:
            assert clock[2]==2 and clock[3]==0 and clock[8:19]==clock[41:52]
        assert all(self.clock_regs[a]==v for a,v in self.lcd_original.items())
        assert struct.unpack('<I',self.read(self.lcd_depth,4))[0]==self.lcd_initial_depth
        assert struct.unpack('<I',self.read(self.lcd_descriptor+12,4))[0]==self.lcd_command
        if self.lcd565_enabled:
            p=self.meta['symbols'];s=struct.unpack('<16I',self.read(p['h1_lcd565_stats'],64))
            present=struct.unpack('<5I',self.read(p['h1pal3_lcd565_present_stats'],20))
            assert s[0]==0x3144434c and s[1]==s[2]==0 and s[3]==s[4]==s[5] and s[3]>0 and s[15]==1,s
            assert self.lcd_16_reads>0 and present[2]>0,'New display path was never exercised'
    def display_report(self):
        out=dict(hardware_verified=False,actual_lcd16_reads=self.lcd_16_reads,lcd32_reads=self.lcd_32_reads,format_writes=self.lcd_writes)
        if self.lcd565_enabled:
            out['ownership_stats']=list(struct.unpack('<16I',self.read(self.meta['symbols']['h1_lcd565_stats'],64)))
            out['present_stats']=list(struct.unpack('<5I',self.read(self.meta['symbols']['h1pal3_lcd565_present_stats'],20)))
        return out

class Lcd565Scene(Lcd565Model,scene.ExactScene):pass
if __name__=='__main__':
    scene.ExactScene=Lcd565Scene;scene.main()
