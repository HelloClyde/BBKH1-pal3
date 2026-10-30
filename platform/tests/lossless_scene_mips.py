"""Compare complete-game color and depth at every frame, with modeled H1 services.

Both binaries consume the same original scene and keyboard route. This is a
pixel-equivalence and cleanup check, never physical FPS evidence.
"""
from pathlib import Path
from array import array
import argparse,hashlib,json,os,struct,time
os.environ['PAL3_MXU_MODEL']='native'
import scenarios_mips as s
from clock_game_mips import ClockRegisterModel
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_PC,UC_MIPS_REG_V0,UC_MIPS_REG_RA

class ExactScene(ClockRegisterModel,s.ScenarioMachine):
    quiet_frames=2
    verify_lcd=False
    count_render_samples=False
    def __init__(self,*args):
        self.renderer=0;self.recorded=-1;self.hashes=[];self.moving=False;self.released=False
        self.verified_lcd_frames=0
        self.opacity_geometry={}
        self.render_instruction_samples={};self.active_render_counter=None
        if self.count_render_samples:self.render_count_payload=args[0].read_bytes()[30812:]
        super().__init__(*args)
        address=self.meta['symbols']['pal3_renderer_render']
        self.uc.hook_add(UC_HOOK_CODE,self.render_entry,begin=address,end=address)
    def render_entry(self,uc,*args):
        self.renderer=uc.reg_read(UC_MIPS_REG_A0)
        if self.count_render_samples and self.stats()[2]+1 in (25,45):
            from pal3_mxu_native_model import InstructionCounter
            assert self.active_render_counter is None
            frame=self.stats()[2]+1;ret=uc.reg_read(UC_MIPS_REG_RA)
            assert 0x83c00020<=ret<0x83ff0000 and frame not in self.render_instruction_samples
            counter=InstructionCounter(self,self.render_count_payload)
            hook=uc.hook_add(UC_HOOK_CODE,self.render_count_end,begin=ret,end=ret)
            self.active_render_counter=(frame,counter,hook)
        if 'pal3_map_opacity_stats' in self.meta['symbols']:
            geometry=struct.unpack('<I',self.read(self.renderer+32,4))[0]
            if geometry and geometry not in self.opacity_geometry:
                # Existing 32-bit geometry prefix; this feature adds no fields.
                tiled=struct.unpack('<I',self.read(geometry+320,4))[0]
                flags=struct.unpack('<256H',self.read(geometry+324,512))
                assert tiled==0 and all(value in (0,1) for value in flags)
                self.opacity_geometry[geometry]=dict(tiled_pointer=tiled,opaque_materials=sum(flags))
    def render_count_end(self,uc,*args):
        frame,counter,hook=self.active_render_counter
        self.render_instruction_samples[frame]=counter.stop()
        uc.hook_del(hook);self.active_render_counter=None
    def event(self,code,key,*args):
        frame=self.stats()[2]
        if frame!=self.recorded and frame and self.renderer:
            self.recorded=frame
            pixels,depth=struct.unpack('<2I',self.read(self.renderer,8))
            color=self.read(pixels,480*272*2)
            self.hashes.append(dict(frame=frame,color=hashlib.sha256(color).hexdigest(),
                depth=hashlib.sha256(self.read(depth,480*272*2)).hexdigest()))
            if self.verify_lcd:
                expected=array('I',(self.rgb_reference[c] for c in array('H',color))).tobytes()
                actual=self.display_rgb888() if hasattr(self,'display_rgb888') else self.read(0x82000000,480*272*4)
                assert actual==expected,('LCD differs from exact RGB565 expansion',frame)
                self.verified_lcd_frames+=1
        if frame>=3 and not self.moving and 'STARTUP_INPUT_RELEASED=1' in self.log():
            self.events.extend([(9,2),(9,35)]);self.moving=True
        if frame>=self.limit-self.quiet_frames and self.moving and not self.released:
            self.events.extend([(10,2),(10,35)]);self.released=True
        return super().event(code,key,*args)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline',type=Path,required=True);p.add_argument('--candidate',type=Path,required=True)
    p.add_argument('--fixture',type=Path,required=True);p.add_argument('--resources',type=Path,required=True)
    p.add_argument('--output-dir',type=Path,required=True);p.add_argument('--frames',type=int,default=60)
    p.add_argument('--quiet-frames',type=int,default=2)
    p.add_argument('--raw-mode',type=int,choices=(0,1,2),help='Task-owned runtime kernel fixture for the complete game')
    p.add_argument('--verify-lcd',action='store_true',help='Also compare every modeled LCD pixel with the original RGB565 expansion')
    p.add_argument('--count-render-samples',action='store_true',help='Count guest renderer instructions for frames25/45; not cycles or physical FPS')
    p.add_argument('--reuse-baseline-report',type=Path,
                   help='Reuse an immutable baseline run with matching BDA, fixture, frame count and quiet interval')
    a=p.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
    assert 2<=a.quiet_frames<a.frames-4
    ExactScene.quiet_frames=a.quiet_frames
    ExactScene.verify_lcd=a.verify_lcd
    ExactScene.count_render_samples=a.count_render_samples
    if a.verify_lcd:
        ExactScene.rgb_reference=[(((c>>11)<<3|(c>>11)>>2)<<16)|(((((c>>5)&63)<<2)|(((c>>5)&63)>>4))<<8)|((c&31)<<3)|((c&31)>>2) for c in range(65536)]
    s.CASES['lossless']={};s.encode=lambda cfg:a.fixture.read_bytes()
    results=[]
    for label,bda in [('baseline',a.baseline),('candidate',a.candidate)]:
        out=a.output_dir/label;out.mkdir(exist_ok=True)
        if label=='baseline' and a.reuse_baseline_report:
            source=a.reuse_baseline_report
            previous=json.loads((source.parent.parent/'verification.json').read_text())
            cached=json.loads(source.read_text())
            sha=hashlib.sha256(bda.read_bytes()).hexdigest()
            original_label=cached['label']
            assert original_label in ('baseline','candidate')
            assert previous['ok'] and cached['ok'] and cached['sha256']==sha==previous[original_label+'_sha256']
            assert previous['fixture_sha256']==hashlib.sha256(a.fixture.read_bytes()).hexdigest()
            assert previous['frames']==len(cached['frames'])==a.frames and previous['quiet_frames']==a.quiet_frames
            if a.count_render_samples:assert set(cached['render_instruction_samples'])=={'25','45'}
            cached['reused_from']=str(source.resolve());cached['reused_original_label']=original_label
            cached['label']='baseline';results.append(cached)
            (out/'verification.json').write_text(json.dumps(cached,indent=2)+'\n')
            continue
        m=ExactScene(bda,a.resources,out,'lossless',a.frames);error=None
        if label=='candidate' and a.raw_mode is not None:
            assert 'pal3_raw_runtime_mode' in m.meta['symbols']
            m.files[(s.PREFIX+'RSMODE.P3T').lower()]=struct.pack('<4I',0x5033524d,1,a.raw_mode,0x5033524d^1^a.raw_mode)
        try:
            while not m.finished and time.monotonic()-m.started<480:
                m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10000000,count=100000000)
                if hasattr(m,'between_model_runs'):m.between_model_runs()
            assert m.finished and m.uc.reg_read(UC_MIPS_REG_V0)==0
            assert not m.allocations and not m.handles and not m.audio_active and not m.gui_active
            assert m.moving and m.released and not ({2,35}&m.physical_keys)
            assert 'SCE_VM=ERROR' not in m.log()
            if hasattr(m,'verify_display_restored'):m.verify_display_restored()
            if a.count_render_samples:assert set(m.render_instruction_samples)=={25,45} and m.active_render_counter is None
            if 'pal3_mxu_raster_verify' in m.meta['symbols']:
                verified=struct.unpack('<16I',m.read(m.meta['symbols']['pal3_mxu_raster_verify'],64))
                assert verified[0]==0x50334d56 and verified[1]>=512 and not verified[2],verified
        except Exception as e:error=repr(e)
        result=dict(label=label,sha256=m.meta['sha256'],frames=m.hashes,error=error,ok=error is None,
                    renderer_address=m.renderer,lcd_verified_frames=m.verified_lcd_frames)
        if hasattr(m,'display_report'):result['display']=m.display_report()
        if a.count_render_samples:
            result['render_instruction_samples']=m.render_instruction_samples
            result['instruction_scope']='Guest instructions inside renderer frames25/45 including nested app calls; not cycles/FPS'
        if 'pal3_row_depth_stats' in m.meta['symbols']:
            values=list(struct.unpack('<6I',m.read(m.meta['symbols']['pal3_row_depth_stats'],24)))
            owner=struct.unpack('<I',m.read(m.meta['symbols']['pal3_row_depth_owner'],4))[0]
            result['row_depth_bounds']=values;result['row_depth_owner']=owner
            assert values[:2]==[0x50335242,1] and all(values[i]>0 for i in (2,3,4)) and owner==0
        if 'pal3_effect_fast_stats' in m.meta['symbols']:
            values=list(struct.unpack('<4I',m.read(m.meta['symbols']['pal3_effect_fast_stats'],16)))
            result['effect_fast_stats']=values
            assert values[:2]==[0x50334546,1] and values[3]<=values[2]
        if 'pal3_color_id_stats' in m.meta['symbols']:
            magic,version=struct.unpack('<2I',m.read(m.meta['symbols']['pal3_color_id_stats'],8))
            assert magic==0x50334349 and version in (1,2)
            count=11 if version==1 else 13
            values=list(struct.unpack('<'+str(count)+'I',m.read(m.meta['symbols']['pal3_color_id_stats'],count*4)))
            owner=struct.unpack('<I',m.read(m.meta['symbols']['pal3_color_id_owner'],4))[0]
            used=struct.unpack('<I',m.read(m.meta['symbols']['pal3_color_id_used'],4))[0]
            result['color_id_prefix']=values;result['color_id_owner']=owner;result['color_id_used']=used
            assert values[9]==0 and owner==used==0
        if 'pal3_scalar_span_stats' in m.meta['symbols']:
            result['scalar_span']=list(struct.unpack('<4I',m.read(m.meta['symbols']['pal3_scalar_span_stats'],16)))
            assert result['scalar_span'][0]==0x50335350 and result['scalar_span'][2]>0
        if 'pal3_raw_opaque_stats' in m.meta['symbols']:
            result['raw_opaque']=list(struct.unpack('<4I',m.read(m.meta['symbols']['pal3_raw_opaque_stats'],16)))
            assert result['raw_opaque'][0]==0x50335257
            if 'pal3_raw_runtime_mode' in m.meta['symbols']:
                result['raw_mode']=struct.unpack('<I',m.read(m.meta['symbols']['pal3_raw_runtime_mode'],4))[0]
                expected=a.raw_mode if label=='candidate' and a.raw_mode is not None else 0
                assert result['raw_mode']==expected
                if expected==0:assert result['raw_opaque'][2]==0 and result['raw_opaque'][3]>0
                else:assert result['raw_opaque'][2]>0
            else:assert result['raw_opaque'][2]>0
        if 'pal3_map_opacity_stats' in m.meta['symbols']:
            result['opacity_stats']=list(struct.unpack('<5I',m.read(m.meta['symbols']['pal3_map_opacity_stats'],20)))
            result['opacity_geometry']=m.opacity_geometry
            v=result['opacity_stats'];assert v[:2]==[0x50334f46,1] and v[2]>0 and v[4]>0
            assert m.opacity_geometry and any(value['opaque_materials']>0 for value in m.opacity_geometry.values())
        if 'pal3_tile_transpose_stats' in m.meta['symbols']:
            result['tile_transpose']=list(struct.unpack('<8I',m.read(m.meta['symbols']['pal3_tile_transpose_stats'],32)))
            values=result['tile_transpose']
            budget=next((int(flag.split('=',1)[1],0) for flag in m.meta['defines'] if flag.startswith('PAL3_TILE_TRANSPOSE_BUDGET=')),3*1024*1024)
            assert values[0]==0x50335458 and values[2]==0 and 0<values[3]<=budget and values[4]>0
        if 'pal3_hz_tests' in m.meta['symbols']:
            result['depth_cull']={name:struct.unpack('<I',m.read(m.meta['symbols']['pal3_hz_'+name],4))[0] for name in ('tests','rejected')}
        if 'pal3_native_map_direct_frames' in m.meta['symbols']:
            result['native_map']={name:struct.unpack('<I',m.read(m.meta['symbols']['pal3_native_map_'+name+'_frames'],4))[0] for name in ('direct','cache')}
        if 'pal3_visibility_stats' in m.meta['symbols']:
            result['visibility']=dict(zip(('loaded','invalid','used','fallback','rejected','inside'),
                struct.unpack('<6I',m.read(m.meta['symbols']['pal3_visibility_stats'],24))))
        if 'pal3_map_order_frames' in m.meta['symbols']:
            result['map_order']={name:struct.unpack('<I',m.read(m.meta['symbols']['pal3_map_order_'+name],4))[0]
                                 for name in ('frames','sectors')}
        if 'pal3_raster_tile_frames' in m.meta['symbols']:
            result['raster_tiles']={name:struct.unpack('<I',m.read(m.meta['symbols']['pal3_raster_tile_'+name],4))[0]
                                    for name in ('frames','flushes','draws','triangles','fallbacks')}
        if 'pal3_near_stats' in m.meta['symbols']:
            result['near16']=dict(zip(('magic','version','frames','flushes','triangles','capacity_flushes','invalid','allocation_failures','max_batch','bytes'),
                struct.unpack('<10I',m.read(m.meta['symbols']['pal3_near_stats'],40))))
        if 'pal3_tile_local_stats' in m.meta['symbols']:
            result['tile_local']=dict(zip(('magic','version','frames','flushes','halves','capacity_flushes','bin_fallback','allocation_failures','bytes'),
                struct.unpack('<9I',m.read(m.meta['symbols']['pal3_tile_local_stats'],36))))
        if 'pal3_visible_stats' in m.meta['symbols']:
            result['visible_buffer']=dict(zip(('magic','version','frames','flushes','halves','capacity_flushes','allocation_failures','bytes','texels'),
                struct.unpack('<9I',m.read(m.meta['symbols']['pal3_visible_stats'],36))))
        if 'pal3_packet_stats' in m.meta['symbols']:
            result['packet_fill']=dict(zip(('magic','version','spans','pixels'),
                struct.unpack('<4I',m.read(m.meta['symbols']['pal3_packet_stats'],16))))
        if 'pal3_mxu_raster_stats' in m.meta['symbols']:
            result['mxu_raster']=dict(zip(('magic','version','spans','pixels','eligible_pixels','alignment_fallback'),
                struct.unpack('<6I',m.read(m.meta['symbols']['pal3_mxu_raster_stats'],24))))
        if 'pal3_mxu_raster_verify' in m.meta['symbols']:
            result['mxu_verification']=list(struct.unpack('<16I',m.read(m.meta['symbols']['pal3_mxu_raster_verify'],64)))
        if 'pal3_occlusion_stats' in m.meta['symbols']:
            result['occlusion']=dict(zip(('magic','version','frames','probes','covered_cells','queries','rejected','allocation_failures','bytes','unsafe_bounds'),
                struct.unpack('<10I',m.read(m.meta['symbols']['pal3_occlusion_stats'],40))))
            for label in ('skipped_pixels','span_queries'):
                symbol='pal3_occlusion_'+label
                if symbol in m.meta['symbols']:result['occlusion'][label]=struct.unpack('<I',m.read(m.meta['symbols'][symbol],4))[0]
        (out/'verification.json').write_text(json.dumps(result,indent=2)+'\n')
        (out/'game.log').write_text(m.log(),encoding='utf8');results.append(result)
        print(json.dumps({k:v for k,v in result.items() if k!='frames'}),flush=True)
        if error:raise RuntimeError(error)
    differing=[(b,c) for b,c in zip(results[0]['frames'],results[1]['frames']) if b!=c]
    report=dict(ok=not differing and len(results[0]['frames'])==len(results[1]['frames'])==a.frames,
        frames=a.frames,quiet_frames=a.quiet_frames,fixture_sha256=hashlib.sha256(a.fixture.read_bytes()).hexdigest(),
        differing=differing,baseline_sha256=results[0]['sha256'],candidate_sha256=results[1]['sha256'],hardware_verified=False)
    if a.verify_lcd:
        report['candidate_lcd_verified_frames']=results[1]['lcd_verified_frames']
        report['ok']=report['ok'] and results[1]['lcd_verified_frames']==a.frames
    (a.output_dir/'verification.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report),flush=True)
    if not report['ok']:raise SystemExit(1)
if __name__=='__main__':main()
