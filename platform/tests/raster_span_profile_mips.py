"""Observe actual opaque-tile scanline lengths in a complete game on PC.

No guest code or game state is replaced. Histograms count attempted fragments,
not visible fragments, cycles or physical FPS.
"""
from collections import Counter
from pathlib import Path
import argparse,hashlib,json,struct,time
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_A2,UC_MIPS_REG_A3,UC_MIPS_REG_SP,UC_MIPS_REG_PC,UC_MIPS_REG_V0
from lcd565_game_mips import Lcd565Scene
from lossless_scene_mips import s

def signed(value):
    return (value&0x7fffffff)-(value&0x80000000)

class SpanProfile(Lcd565Scene):
    sample_frames=(25,45)
    texture_layout=False
    def __init__(self,*args):
        self.samples={frame:{64:Counter(),128:Counter()} for frame in self.sample_frames}
        self.calls=Counter()
        self.layout_samples={frame:{64:Counter(),128:Counter()} for frame in self.sample_frames}
        self.texture_fragments=Counter();self.tile_allocations={}
        self.uniform_textures={}
        super().__init__(*args)
        for size in (64,128):
            address=self.meta['symbols']['pal3_plane_half_tiled_uv'+str(size)]
            self.uc.hook_add(UC_HOOK_CODE,self.half_entry,user_data=size,begin=address,end=address)
    def half_entry(self,uc,address,length,size):
        frame=self.stats()[2]+1
        if frame not in self.samples:return
        orientation='u_dominant';texture=0
        if self.texture_layout:
            # Offsets audited from this immutable production ELF's DWARF.
            assert self.meta['sha256']=='092c4e95215966df09aae01b0675934efd5ba16abff756e4f47cbfac49db4458'
            stack=uc.reg_read(UC_MIPS_REG_SP)
            gradient=struct.unpack('<I',self.read(stack+32,4))[0]
            du,dv=struct.unpack('<2i',self.read(gradient+4,8))
            orientation='v_dominant' if abs(dv)>abs(du) else 'u_dominant'
            texture=struct.unpack('<I',self.read(stack+44,4))[0]
            if (texture,size) not in self.uniform_textures:
                data=self.read(texture,size*size*2)
                self.uniform_textures[(texture,size)]=dict(
                    uniform=data==data[:2]*(size*size),color=struct.unpack('<H',data[:2])[0],
                    uniform_tiles=sum(data[i:i+128]==data[i:i+2]*64 for i in range(0,len(data),128)),
                    tiles=size*size//64)
            geometry=struct.unpack('<I',self.read(uc.reg_read(UC_MIPS_REG_A0)+32,4))[0]
            if geometry and geometry not in self.tile_allocations:
                tiled=struct.unpack('<I',self.read(geometry+320,4))[0]
                if tiled:
                    allocated,magic=struct.unpack('<2I',self.read(tiled-8,8))
                    assert magic==0x50334d45 and allocated%40960==0
                    slots=struct.unpack('<256H',self.read(geometry+324,512))
                    self.tile_allocations[geometry]=dict(bytes=allocated,slots=allocated//40960,
                        opaque_slots=sum(bool(value) for value in slots))
        width=struct.unpack('<i',self.read(self.meta['symbols']['pal3_view_width'],4))[0]
        height=struct.unpack('<i',self.read(self.meta['symbols']['pal3_view_height'],4))[0]
        assert (width,height)==(480,272)
        start=signed(uc.reg_read(UC_MIPS_REG_A1));end=signed(uc.reg_read(UC_MIPS_REG_A2))
        left=uc.reg_read(UC_MIPS_REG_A3)&0xffffffff
        right,left_step,right_step=struct.unpack('<3I',self.read(uc.reg_read(UC_MIPS_REG_SP)+16,12))
        if start<0:
            left=(left-left_step*start)&0xffffffff
            right=(right-right_step*start)&0xffffffff
            start=0
        self.calls[frame]+=1
        for y in range(start,min(end,height)):
            n=max(0,min(width,signed(right)>>16)-max(0,signed(left)>>16))
            if n:
                self.samples[frame][size][n]+=1
                if self.texture_layout:
                    self.layout_samples[frame][size][orientation]+=n
                    self.texture_fragments[(texture,size,orientation)]+=n
            left=(left+left_step)&0xffffffff;right=(right+right_step)&0xffffffff

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for key in ('bda','resources','fixture','reference','output-dir'):
        parser.add_argument('--'+key,type=Path,required=True)
    parser.add_argument('--texture-layout',action='store_true')
    args=parser.parse_args();args.output_dir.mkdir(parents=True,exist_ok=True)
    reference=json.loads(args.reference.read_text())
    comparison=json.loads((args.reference.parent.parent/'verification.json').read_text())
    assert reference['ok'] and comparison['ok']
    assert reference['sha256']==hashlib.sha256(args.bda.read_bytes()).hexdigest()
    assert comparison['fixture_sha256']==hashlib.sha256(args.fixture.read_bytes()).hexdigest()
    frames=len(reference['frames']);SpanProfile.quiet_frames=comparison['quiet_frames']
    SpanProfile.texture_layout=args.texture_layout
    s.CASES['span-profile']={};s.encode=lambda cfg:args.fixture.read_bytes()
    machine=SpanProfile(args.bda,args.resources,args.output_dir,'span-profile',frames)
    error=None
    try:
        while not machine.finished and time.monotonic()-machine.started<600:
            machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
        assert machine.finished and machine.uc.reg_read(UC_MIPS_REG_V0)==0
        assert not machine.allocations and not machine.handles and not machine.audio_active and not machine.gui_active
        assert machine.hashes==reference['frames'],'Observer changed a frame'
        machine.verify_display_restored()
        # A fixed indoor camera can reuse its cached map in a sampled frame.
        # Zero shader calls then means no map redraw, not a failed observer.
        assert any(machine.calls[frame]>0 for frame in machine.sample_frames)
        assert 'SCE_VM=ERROR' not in machine.log()
    except Exception as exception:error=repr(exception)
    samples=[]
    for frame,by_size in machine.samples.items():
        histogram=sum(by_size.values(),Counter())
        total=sum(n*count for n,count in histogram.items())
        samples.append(dict(frame=frame,half_calls=machine.calls[frame],spans=sum(histogram.values()),
            attempted_fragments=total,histogram=dict(sorted(histogram.items())),
            by_size={size:dict(sorted(hist.items())) for size,hist in by_size.items()},
            eligible={n:dict(spans=sum(c for length,c in histogram.items() if length>=n),
                fragments=sum(length*c for length,c in histogram.items() if length>=n),
                fraction=sum(length*c for length,c in histogram.items() if length>=n)/total if total else 0)
                for n in (8,16,24,32,48,64,96,128)}))
    report=dict(ok=error is None,error=error,sha256=reference['sha256'],hardware_verified=False,
        kind='Read-only full-game scanline histogram; attempted fragments, not physical timing',
        identical_frames=len(machine.hashes) if machine.hashes==reference['frames'] else 0,samples=samples)
    if args.texture_layout:
        report['texture_layout']=dict(allocations=machine.tile_allocations,frames=machine.layout_samples,
            texture_fragments=[dict(texture=texture,size=size,orientation=orientation,fragments=count,
                **machine.uniform_textures[(texture,size)])
                for (texture,size,orientation),count in machine.texture_fragments.most_common()])
    (args.output_dir/'verification.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(dict(ok=report['ok'],error=error,samples=[{k:v for k,v in item.items() if k not in ('histogram','by_size')} for item in samples]),indent=2),flush=True)
    if error:raise SystemExit(1)

if __name__=='__main__':main()
