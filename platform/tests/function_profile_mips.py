"""Read-only exclusive function instruction counts from the stable full game.

Guest instruction counts and DIV occurrences are not physical cycles/FPS.
The host callback neither modifies guest RAM/registers nor opens H1 tools.
"""
from array import array
from pathlib import Path
import argparse, ctypes as c, hashlib, json, os, struct, subprocess, time
from elftools.elf.elffile import ELFFile
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_PC, UC_MIPS_REG_RA, UC_MIPS_REG_V0
from unicorn.unicorn_py3.unicorn import uclib
from lcd565_game_mips import Lcd565Scene
from lossless_scene_mips import s

ROOT=Path(__file__).resolve().parents[2]

def prepare():
    source=Path(__file__).with_name('pal3_function_profile_model.c')
    folder=ROOT/'build/function-profile-model';folder.mkdir(parents=True,exist_ok=True)
    path=folder/(hashlib.sha256(source.read_bytes()).hexdigest()[:16]+'.dll')
    if not path.exists():
        env=os.environ.copy();env['PATH']=r'C:\msys64\ucrt64\bin;'+env.get('PATH','')
        temporary=path.with_suffix('.building.dll')
        subprocess.run([r'C:\msys64\ucrt64\bin\gcc.exe','-std=c11','-O3','-shared',str(source),'-o',str(temporary)],check=True,env=env,timeout=30)
        temporary.replace(path)
    return path

def category(name):
    if name.startswith('pal3_plane_half_raw'):return 'map_raw_fill'
    if name.startswith('pal3_plane_half_tiled'):return 'map_tiled_fill'
    if name.startswith('pal3_plane_half'):return 'map_other_fill'
    if name.startswith(('pal3_raster_half','pal3_draw_span')):return 'edge_raster'
    if name.startswith('pal3_project'):return 'projection'
    if name.startswith(('pal3_setup_edge','pal3_draw_triangle','pal3_plane_triangle')):return 'triangle_setup'
    if name.startswith(('pal3_draw_actor','pal3_actor_bounds','pal3_actor_depth','pal3_actor_unit')):return 'actor_prepare'
    if name.startswith(('pal3_transform_batch','pal3_accel_')):return 'transform_shared'
    if name.startswith(('pal3_world_to_camera','pal3_camera_build','pal3_camera_bounds')):return 'camera_shared'
    if name.startswith(('pal3_draw_map','pal3_cached_map','pal3_index_map')):return 'map_prepare'
    if name.startswith(('pal3_apply_edge_aa','pal3_edge_aa_pair')):return 'antialias'
    return 'other'

class State(c.Structure):
    _fields_=[(name,c.c_uint64) for name in ('begin','end','mxu_begin','mxu_end')]+[
        ('function_ids',c.POINTER(c.c_uint16)),('division_ops',c.POINTER(c.c_uint8)),
        ('counts',c.POINTER(c.c_uint64)),('divisions',c.POINTER(c.c_uint64)),('function_count',c.c_uint32)]

class FunctionCounter:
    def __init__(self,machine):
        self.machine=machine
        self.runtime_dir=os.add_dll_directory(r'C:\msys64\ucrt64\bin')
        self.library=c.CDLL(str(prepare()))
        payload=machine.profile_bda.read_bytes()[30812:]
        size=(len(payload)+3)//4
        self.ids=(c.c_uint16*size)();self.divops=(c.c_uint8*size)()
        self.functions=[dict(name='<unattributed>',category='other',address=0,size=0)]
        with machine.profile_bda.with_suffix('.elf').open('rb') as stream:
            elf=ELFFile(stream);symbols=elf.get_section_by_name('.symtab')
            ranges=[(int(symbol['st_value']),int(symbol['st_size']),symbol.name) for symbol in symbols.iter_symbols()
                    if symbol['st_info']['type']=='STT_FUNC' and symbol['st_size'] and symbol['st_value']>=0x83c00020]
        seen={}
        for address,length,name in sorted(ranges):
            start=(address-0x83c00020)//4;end=(address+length-0x83c00020+3)//4
            assert 0<=start<end<=size,(name,hex(address),length)
            key=(address,length)
            if key in seen:continue
            id=len(self.functions);assert id<65535
            seen[key]=id;self.functions.append(dict(name=name,category=category(name),address=address,size=length))
            for index in range(start,end):
                assert self.ids[index]==0,(name,index,self.ids[index])
                self.ids[index]=id
        for index in range(len(payload)//4):
            word=struct.unpack_from('<I',payload,index*4)[0]
            self.divops[index]=int(word>>26==0 and word&63 in (26,27)) | (int(word>>26==28)<<1)
        self.counts=(c.c_uint64*len(self.functions))();self.divisions=(c.c_uint64*len(self.functions))()
        first=payload.index(struct.pack('<I',0x50334d58))+4
        last=payload.index(struct.pack('<I',0x50334d59),first)
        self.state=State(0x83c00020,0x83c00020+len(payload),0x83c00020+first,0x83c00020+last,
                         self.ids,self.divops,self.counts,self.divisions,len(self.functions))
        self.mxu_before=machine.mxu['operations'];self.hook=c.c_size_t()
        status=uclib.uc_hook_add(machine.uc._uch,c.byref(self.hook),UC_HOOK_CODE,
            c.cast(self.library.pal3_function_profile_hook,c.c_void_p),c.byref(self.state),
            c.c_uint64(self.state.begin),c.c_uint64(self.state.end-1))
        assert status==0,status
    def stop(self):
        assert uclib.uc_hook_del(self.machine.uc._uch,self.hook)==0
        self.runtime_dir.close()
        rows=[dict(**function,instructions=int(self.counts[index]),divisions=int(self.divisions[index]))
              for index,function in enumerate(self.functions) if self.counts[index]]
        mxu=self.machine.mxu['operations']-self.mxu_before
        groups={}
        for row in rows:
            value=groups.setdefault(row['category'],dict(instructions=0,divisions=0))
            value['instructions']+=row['instructions'];value['divisions']+=row['divisions']
        groups['mxu_extension']=dict(instructions=mxu,divisions=0)
        return dict(total_instructions=sum(row['instructions'] for row in rows)+mxu,
                    categories=groups,functions=sorted(rows,key=lambda row:row['instructions'],reverse=True))

class ProfileScene(Lcd565Scene):
    count_render_samples=False
    def __init__(self,bda,*args):
        self.profile_bda=bda;self.profile_samples={};self.active_profile=None
        super().__init__(bda,*args)
    def render_entry(self,uc,*args):
        super().render_entry(uc,*args)
        frame=self.stats()[2]+1
        if frame in (25,45):
            assert self.active_profile is None and frame not in self.profile_samples
            ret=uc.reg_read(UC_MIPS_REG_RA)
            assert 0x83c00020<=ret<0x83ff0000
            counter=FunctionCounter(self)
            hook=uc.hook_add(UC_HOOK_CODE,self.profile_end,begin=ret,end=ret)
            self.active_profile=(frame,counter,hook)
    def profile_end(self,uc,*args):
        frame,counter,hook=self.active_profile
        self.profile_samples[frame]=counter.stop();uc.hook_del(hook);self.active_profile=None

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--prepare',action='store_true')
    for key in ('bda','resources','fixture','reference','output-dir'):p.add_argument('--'+key,type=Path)
    a=p.parse_args()
    if a.prepare:print(prepare());return
    assert all(getattr(a,k) is not None for k in ('bda','resources','fixture','reference','output_dir'))
    a.output_dir.mkdir(parents=True,exist_ok=True)
    reference=json.loads(a.reference.read_text());comparison=json.loads((a.reference.parent.parent/'verification.json').read_text())
    assert reference['ok'] and comparison['ok'] and reference['sha256']==hashlib.sha256(a.bda.read_bytes()).hexdigest()
    assert comparison['fixture_sha256']==hashlib.sha256(a.fixture.read_bytes()).hexdigest()
    assert set(reference['render_instruction_samples'])=={'25','45'}
    ProfileScene.quiet_frames=comparison['quiet_frames'];ProfileScene.verify_lcd=True
    s.CASES['function-profile']={};s.encode=lambda cfg:a.fixture.read_bytes()
    m=ProfileScene(a.bda,a.resources,a.output_dir,'function-profile',len(reference['frames']))
    m.rgb_reference=m.lcd_lookup;error=None
    try:
        while not m.finished and time.monotonic()-m.started<480:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
        assert m.finished and m.uc.reg_read(UC_MIPS_REG_V0)==0
        assert m.hashes==reference['frames'] and m.verified_lcd_frames==len(m.hashes)
        assert not m.allocations and not m.handles and not m.audio_active and not m.gui_active
        assert set(m.profile_samples)=={25,45} and m.active_profile is None
        m.verify_display_restored()
        for frame,value in m.profile_samples.items():
            assert value['total_instructions']==reference['render_instruction_samples'][str(frame)],(frame,value['total_instructions'],reference['render_instruction_samples'][str(frame)])
    except Exception as e:error=repr(e)
    result=dict(ok=error is None,error=error,hardware_verified=False,sha256=reference['sha256'],
        identical_frames=len(m.hashes) if m.hashes==reference['frames'] else 0,
        scope='Exclusive guest instructions and DIV occurrences; matches independent total counter; not cycles/FPS',
        samples=m.profile_samples,display=m.display_report())
    (a.output_dir/'verification.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps({k:v for k,v in result.items() if k!='samples'}),flush=True)
    if error:raise SystemExit(1)

if __name__=='__main__':main()
