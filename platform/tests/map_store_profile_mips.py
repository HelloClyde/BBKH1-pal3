"""Observe actual map color stores without altering the ordinary MIPS game.

Counts explain overdraw; they are not physical frame-rate or bandwidth data.
"""
from pathlib import Path
import argparse,json,struct,time
from unicorn import UC_HOOK_CODE,UC_HOOK_MEM_WRITE,UC_HOOK_MEM_READ
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_A2,UC_MIPS_REG_A3,UC_MIPS_REG_RA,UC_MIPS_REG_PC,UC_MIPS_REG_V0,UC_MIPS_REG_SP
from lossless_scene_mips import ExactScene,s

class MapStores(ExactScene):
    observe_texture_reads=False
    observe_span_coverage=False
    sample_frames=(25,55)
    def __init__(self,*args):
        self.sample_frame=None;self.sample_seen=-1;self.pixel_stores=0
        self.map_return=None;self.store_hook=None;self.samples=[]
        self.material_calls=0;self.material_switches=0;self.last_material=None;self.materials=set()
        self.texture_reads=0;self.texture_hooks={}
        self.half_calls=0;self.half_switches=0;self.last_half_texture=None
        self.half_fragments=0
        self.map_calls=0
        super().__init__(*args)
        # Include deferred work drained after draw_map_subset returns. Watching
        # only the subset misses the final batch in queued rasterizers.
        address=self.meta['symbols']['pal3_draw_map']
        self.uc.hook_add(UC_HOOK_CODE,self.map_enter,begin=address,end=address)
        address=self.meta['symbols']['pal3_draw_triangle']
        self.uc.hook_add(UC_HOOK_CODE,self.triangle_enter,begin=address,end=address)
        for name in ('pal3_plane_half','pal3_plane_half_tiled','pal3_plane_half_tiled_uv64','pal3_plane_half_tiled_uv128'):
            if name in self.meta['symbols']:
                address=self.meta['symbols'][name]
                self.uc.hook_add(UC_HOOK_CODE,self.half_enter,begin=address,end=address)
        if self.observe_texture_reads:
            for name in ('pal3_plane_half_tiled','pal3_plane_half_tiled_uv64','pal3_plane_half_tiled_uv128'):
                if name in self.meta['symbols']:
                    address=self.meta['symbols'][name]
                    self.uc.hook_add(UC_HOOK_CODE,self.tiled_enter,begin=address,end=address)

    def half_enter(self,uc,*args):
        if self.sample_frame is None or self.map_return is None:return
        texture=struct.unpack('<I',self.read(uc.reg_read(UC_MIPS_REG_SP)+44,4))[0]
        self.half_calls+=1;self.half_switches+=self.last_half_texture is not None and texture!=self.last_half_texture
        self.last_half_texture=texture
        if self.observe_span_coverage:
            def signed(v):return (v&0x7fffffff)-(v&0x80000000)
            start=signed(uc.reg_read(UC_MIPS_REG_A1));end=signed(uc.reg_read(UC_MIPS_REG_A2));left=uc.reg_read(UC_MIPS_REG_A3)
            right,ls,rs=struct.unpack('<3I',self.read(uc.reg_read(UC_MIPS_REG_SP)+16,12))
            if start<0:left=(left-ls*start)&0xffffffff;right=(right-rs*start)&0xffffffff;start=0
            for y in range(start,min(end,272)):
                self.half_fragments+=max(0,min(480,signed(right)>>16)-max(0,signed(left)>>16))
                left=(left+ls)&0xffffffff;right=(right+rs)&0xffffffff

    def tiled_enter(self,uc,*args):
        if self.sample_frame is None or self.map_return is None:return
        # Original half ABI has texture at SP+44 and side length at SP+48.
        texture,size=struct.unpack('<2I',self.read(uc.reg_read(UC_MIPS_REG_SP)+44,8))
        assert 0x81000000<=texture<0x83c00000 and size in (64,128,256),(hex(texture),size)
        key=(texture,size)
        if key not in self.texture_hooks:
            address=texture&0x1fffffff
            self.texture_hooks[key]=self.uc.hook_add(UC_HOOK_MEM_READ,self.texture_read,begin=address,end=address+size*size*2-1)

    def texture_read(self,uc,access,address,size,value,data):
        self.texture_reads+=size//2

    def triangle_enter(self,uc,*args):
        if self.sample_frame is None or self.map_return is None:return
        # o32: renderer + three 20-byte vertices put the texture at SP+64.
        texture=struct.unpack('<I',self.read(uc.reg_read(UC_MIPS_REG_SP)+64,4))[0]
        assert 0x81000000<=texture<0x83c00000,('Re-audit triangle ABI',hex(texture))
        self.material_calls+=1
        self.material_switches+=self.last_material is not None and texture!=self.last_material
        self.last_material=texture;self.materials.add(texture)

    def store(self,uc,access,address,size,value,data):
        if self.sample_frame is not None:self.pixel_stores+=size//2

    def map_leave(self,uc,*args):
        for hook in self.texture_hooks.values():self.uc.hook_del(hook)
        self.texture_hooks={}
        if self.store_hook is not None:self.uc.hook_del(self.store_hook);self.store_hook=None
        if self.map_return is not None:self.uc.hook_del(self.map_return);self.map_return=None

    def map_enter(self,uc,*args):
        if self.sample_frame is None:return
        assert self.map_return is None
        self.map_calls+=1
        renderer=uc.reg_read(UC_MIPS_REG_A0)
        if self.observe_span_coverage:
            assert struct.unpack('<i',self.read(self.meta['symbols']['pal3_view_width'],4))[0]==480
            assert struct.unpack('<i',self.read(self.meta['symbols']['pal3_view_height'],4))[0]==272
        pixels=struct.unpack('<I',self.read(renderer,4))[0]&0x1fffffff
        after=uc.reg_read(UC_MIPS_REG_RA)
        self.store_hook=self.uc.hook_add(UC_HOOK_MEM_WRITE,self.store,begin=pixels,end=pixels+480*272*2-1)
        self.map_return=self.uc.hook_add(UC_HOOK_CODE,self.map_leave,begin=after,end=after)

    def event(self,*args):
        frame=self.stats()[2]
        if frame!=self.sample_seen:
            if self.sample_frame is not None:
                assert self.map_return is None and self.store_hook is None
                self.samples.append(dict(frame=frame,map_color_pixel_stores=self.pixel_stores,
                    triangle_calls=self.material_calls,texture_switches=self.material_switches,unique_textures=len(self.materials)))
                self.samples[-1]['map_calls']=self.map_calls
                self.samples[-1]['map_observation']='map entry observed; may emit no geometry' if self.map_calls else 'no map call in this frame'
                self.samples[-1].update(actual_half_calls=self.half_calls,actual_half_texture_switches=self.half_switches)
                if self.observe_span_coverage:self.samples[-1]['planar_fragment_candidates']=self.half_fragments
                if self.observe_texture_reads:self.samples[-1]['opaque_tiled_texel_reads']=self.texture_reads
                self.sample_frame=None
            if frame+1 in self.sample_frames:
                self.sample_frame=frame+1;self.pixel_stores=0;self.texture_reads=0
                self.material_calls=self.material_switches=0;self.last_material=None;self.materials=set()
                self.half_calls=self.half_switches=0;self.last_half_texture=None
                self.half_fragments=0
                self.map_calls=0
            self.sample_seen=frame
        return super().event(*args)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('bda','resources','fixture','baseline-report','output-dir'):
        p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--verify-lcd',action='store_true')
    p.add_argument('--texture-reads',action='store_true',help='Count actual opaque tiled texture loads in sampled map passes')
    p.add_argument('--span-coverage',action='store_true',help='Count exact planar pixel-loop visits from actual half parameters in native 480x272 view')
    p.add_argument('--sample-frames',type=int,nargs='+',default=[25,55],help='Frames to observe; a cached frame legitimately has no map calls')
    a=p.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
    reference=json.loads(a.baseline_report.read_text())
    parent=json.loads((a.baseline_report.parent.parent/'verification.json').read_text())
    import hashlib
    frames=parent['frames'];quiet=parent['quiet_frames']
    assert reference['ok'] and parent['ok'] and frames>=56 and len(reference['frames'])==frames and 2<=quiet<frames-4
    assert a.sample_frames==sorted(set(a.sample_frames)) and all(1<=f<frames for f in a.sample_frames)
    assert hashlib.sha256(a.fixture.read_bytes()).hexdigest()==parent['fixture_sha256']
    s.CASES['map-stores']={};s.encode=lambda config:a.fixture.read_bytes();MapStores.quiet_frames=quiet
    MapStores.verify_lcd=a.verify_lcd
    MapStores.observe_texture_reads=a.texture_reads
    MapStores.observe_span_coverage=a.span_coverage
    MapStores.sample_frames=tuple(a.sample_frames)
    if a.verify_lcd:
        MapStores.rgb_reference=[(((c>>11)<<3|(c>>11)>>2)<<16)|(((((c>>5)&63)<<2)|(((c>>5)&63)>>4))<<8)|((c&31)<<3)|((c&31)>>2) for c in range(65536)]
    m=MapStores(a.bda,a.resources,a.output_dir,'map-stores',frames);error=None
    try:
        while not m.finished and time.monotonic()-m.started<900:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
        assert m.finished and m.uc.reg_read(UC_MIPS_REG_V0)==0
        assert not m.allocations and not m.handles and not m.audio_active and not m.gui_active
        assert m.hashes==reference['frames'] and len(m.hashes)==frames
        assert [row['frame'] for row in m.samples]==a.sample_frames
        # A reused map cache produces no pal3_draw_map call. Keep this zero
        # sample explicit instead of treating it as a rendering failure.
        assert any(row['map_calls'] and row['triangle_calls'] and row['map_color_pixel_stores'] for row in m.samples)
        for row in m.samples:
            if not row['map_calls']:
                assert not any(row[key] for key in ('triangle_calls','actual_half_calls','map_color_pixel_stores','texture_switches'))
                assert not row.get('planar_fragment_candidates',0) and not row.get('opaque_tiled_texel_reads',0)
        if a.verify_lcd:assert m.verified_lcd_frames==frames
        if 'pal3_mxu_raster_verify' in m.meta['symbols']:
            verified=struct.unpack('<16I',m.read(m.meta['symbols']['pal3_mxu_raster_verify'],64))
            assert verified[0]==0x50334d56 and verified[1]>=512 and not verified[2],verified
    except Exception as exception:error=repr(exception)
    result=dict(ok=error is None,error=error,sha256=m.meta['sha256'],samples=m.samples,
        identical_color_depth_frames=frames if m.hashes==reference['frames'] else 0,hardware_verified=False,
        lcd_verified_frames=m.verified_lcd_frames,renderer_address=m.renderer,
        kind='Observed guest map color stores; model counts, not hardware timing')
    result['observation_scope']='all pal3_draw_map calls in sampled frames, including final deferred flush and retail overlay calls through this entry'
    if 'pal3_near_stats' in m.meta['symbols']:
        result['near16']=dict(zip(('magic','version','frames','flushes','triangles','capacity_flushes','invalid','allocation_failures','max_batch','bytes'),
            struct.unpack('<10I',m.read(m.meta['symbols']['pal3_near_stats'],40))))
    if 'pal3_commute_stats' in m.meta['symbols']:
        result['commute_order']=dict(zip(('magic','version','passes','flushes','halves','tests','swaps','unsafe','empty'),
            struct.unpack('<9I',m.read(m.meta['symbols']['pal3_commute_stats'],36))))
    if 'pal3_commute_plane_stats' in m.meta['symbols']:
        result['commute_planes']=dict(zip(('tests','swaps'),struct.unpack('<2I',m.read(m.meta['symbols']['pal3_commute_plane_stats'],8))))
    if 'pal3_commute_cull_stats' in m.meta['symbols']:
        result['commute_culling']=dict(zip(('tests','edge_tests','hidden','bbox_pixels'),struct.unpack('<4I',m.read(m.meta['symbols']['pal3_commute_cull_stats'],16))))
    if 'pal3_partial_stats' in m.meta['symbols']:
        result['partial_occlusion']=dict(zip(('tests','plane_proofs','cut_halves','emitted_halves','overlap_bbox'),struct.unpack('<5I',m.read(m.meta['symbols']['pal3_partial_stats'],20))))
    if 'pal3_commute_fast_bounds_stats' in m.meta['symbols']:
        result['checked_bounds']=dict(zip(('fast','original_fallback','empty'),struct.unpack('<3I',m.read(m.meta['symbols']['pal3_commute_fast_bounds_stats'],12))))
    if 'pal3_occlusion_stats' in m.meta['symbols']:
        result['occlusion']=dict(zip(('magic','version','frames','probes','covered_cells','queries','rejected','allocation_failures','bytes','unsafe_bounds'),
            struct.unpack('<10I',m.read(m.meta['symbols']['pal3_occlusion_stats'],40))))
        for label in ('skipped_pixels','span_queries'):
            symbol='pal3_occlusion_'+label
            if symbol in m.meta['symbols']:result['occlusion'][label]=struct.unpack('<I',m.read(m.meta['symbols'][symbol],4))[0]
    if 'pal3_partial_profile_stats' in m.meta['symbols']:
        result['partial_profile']=list(struct.unpack('<15I',m.read(m.meta['symbols']['pal3_partial_profile_stats'],60)))
    if 'pal3_mxu_raster_stats' in m.meta['symbols']:
        result['mxu_raster']=dict(zip(('magic','version','spans','pixels','eligible_pixels','alignment_fallback'),struct.unpack('<6I',m.read(m.meta['symbols']['pal3_mxu_raster_stats'],24))))
    if 'pal3_mxu_raster_verify' in m.meta['symbols']:
        result['mxu_verification']=list(struct.unpack('<16I',m.read(m.meta['symbols']['pal3_mxu_raster_verify'],64)))
    (a.output_dir/'verification.json').write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result,indent=2),flush=True)
    if error:raise SystemExit(1)

if __name__=='__main__':main()
