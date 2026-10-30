"""Full game menu transitions and movie-entry exclusion, with no video play.

The null movie-open probe invokes the actual compiled entry in the same PC
model, restores the CPU context, and preserves its display-mode side effects.
No hardware, file writes to original resources, or standalone device EXEC.
"""
import struct
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_CP0_STATUS,UC_MIPS_REG_PC,UC_MIPS_REG_RA,UC_MIPS_REG_SP,UC_MIPS_REG_V0
import lossless_scene_mips as scene
from lcd565_game_mips import Lcd565Scene

class LifecycleScene(Lcd565Scene):
    def __init__(self,*args,**kwargs):
        self.lifecycle_frame=-1;self.menu_seen=False;self.resumed_seen=False
        self.movie_probe_pending=False;self.movie_probe_done=False;self.movie_probe_finished=False
        self.menu_map_count=0
        self.pending_probe=None;self.viewport_probe_done=False;self.message_probe_done=False;self.message_guard_seen=False
        self.probe_entries={}
        super().__init__(*args,**kwargs)
        self.uc.hook_add(UC_HOOK_CODE,self.probe_return,begin=0x80003ff0,end=0x80003ff0)
    def probe_return(self,uc,*args):
        self.movie_probe_finished=True;uc.emu_stop()
    def event(self,*args):
        frame=self.stats()[2]
        if frame!=self.lifecycle_frame:
            self.lifecycle_frame=frame
            if frame==24:self.events.append((9,36))
            elif frame==26:self.events.append((10,36))
            elif frame==36:self.events.append((9,24)) # H1_KEY_ESCAPE from h1_input.h
            elif frame==38:self.events.append((10,24))
            if frame==30:
                assert 'MENU=OPEN' in self.log();self.menu_seen=True
                assert struct.unpack('<I',self.read(self.lcd_depth,4))[0]==self.lcd_initial_depth
                self.menu_map_count=self.world_map_count()
            if frame==50:
                assert self.world_map_count()>self.menu_map_count,'World rendering did not resume after menu close'
                self.resumed_seen=True
                if self.lcd565_enabled:assert struct.unpack('<I',self.read(self.lcd_depth,4))[0]==16
            if frame==55 and not self.movie_probe_done:
                self.pending_probe='movie';self.uc.emu_stop()
            elif frame==60 and not self.viewport_probe_done:
                self.pending_probe='viewport';self.uc.emu_stop()
            elif frame==65 and not self.message_probe_done:
                self.pending_probe='message';self.uc.emu_stop()
        return super().event(*args)
    def world_map_count(self):
        return sum(struct.unpack('<I',self.read(self.meta['symbols']['pal3_native_map_'+name+'_frames'],4))[0] for name in ('direct','cache'))
    def between_model_runs(self):
        if self.pending_probe is None:return
        kind=self.pending_probe;self.pending_probe=None
        expected=self.display_rgb888();context=self.uc.context_save()
        irq=self.uc.reg_read(UC_MIPS_REG_CP0_STATUS)
        if self.lcd565_enabled:assert struct.unpack('<I',self.read(self.lcd_depth,4))[0]==16
        def call(name,a0=0,a1=0):
            self.movie_probe_finished=False
            self.uc.reg_write(UC_MIPS_REG_SP,0x83a0fff0) # PC model-owned scratch outside heap/app stack.
            self.uc.reg_write(UC_MIPS_REG_RA,0x80003ff0)
            self.uc.reg_write(UC_MIPS_REG_A0,a0);self.uc.reg_write(UC_MIPS_REG_A1,a1)
            entry_name=name
            if name=='h1pal3_set_view' and name not in self.meta['symbols']:
                # Baseline GCC split body: objdump confirms unchanged A0/A1
                # width/height ABI, with only valid-argument checks omitted.
                assert not self.lcd565_enabled and 1<=a0<=480 and 1<=a1<=272
                entry_name='h1pal3_set_view.part.0'
            self.probe_entries[name]=entry_name
            self.uc.emu_start(self.meta['symbols'][entry_name],0,count=10_000_000)
            assert self.movie_probe_finished and self.uc.reg_read(UC_MIPS_REG_CP0_STATUS)==irq
            return self.uc.reg_read(UC_MIPS_REG_V0)
        try:
            if kind=='movie':
                assert call('pal3_movie_open')==0xffffffff
                assert self.display_rgb888()==expected,'Movie entry changed displayed pixel colors'
                self.movie_probe_done=True
            elif kind=='viewport':
                call('h1pal3_set_view',320,240)
                assert not any(self.display_rgb888()),'Viewport clear did not use native 32-bit layout'
                call('h1pal3_set_view',480,272)
                assert not any(self.display_rgb888());self.viewport_probe_done=True
            else:
                self.write(0x83a08000,b'MODEL\0');self.write(0x83a08100,b'LCD565 lifecycle model\0')
                call('bda_msgbox',0x83a08000,0x83a08100)
                assert self.display_rgb888()==expected;self.message_probe_done=True
            assert struct.unpack('<I',self.read(self.lcd_depth,4))[0]==self.lcd_initial_depth
        finally:self.uc.context_restore(context)
    def message(self,parent,text,title,flags,*args):
        assert struct.unpack('<I',self.read(self.lcd_depth,4))[0]==self.lcd_initial_depth,'Native GUI used before LCD mode restoration'
        if self.string(text)=='LCD565 lifecycle model':self.message_guard_seen=True
        return super().message(parent,text,title,flags,*args)
    def verify_display_restored(self):
        super().verify_display_restored()
        assert self.menu_seen and self.resumed_seen and self.movie_probe_done and self.viewport_probe_done and self.message_probe_done and self.message_guard_seen
        if self.lcd565_enabled:
            values=struct.unpack('<16I',self.read(self.meta['symbols']['h1_lcd565_stats'],64))
            assert values[3]>=5,'Expected menu/movie/viewport/message ownership transitions'
    def display_report(self):
        result=super().display_report();result.update(menu_transition_seen=self.menu_seen,
            field_resumed=self.resumed_seen,null_movie_entry_restored=self.movie_probe_done,video_played=False)
        result.update(viewport_restored=self.viewport_probe_done,message_entry_restored=self.message_guard_seen,compiled_probe_entries=self.probe_entries)
        return result
if __name__=='__main__':
    scene.ExactScene=LifecycleScene;scene.main()
