"""PC-only full ordinary game training, then export official gcov byte stream.

No H1 tool/client/USB or EXEC ABI. Instrumented images are never deployed.
"""
from pathlib import Path
import argparse,hashlib,json,struct,time
from array import array
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_SP,UC_MIPS_REG_RA,UC_MIPS_REG_PC,UC_MIPS_REG_GP,UC_MIPS_REG_V0
from lcd565_game_mips import Lcd565Scene
from lossless_scene_mips import s

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('bda','resources','fixture','reference','output-dir'):p.add_argument('--'+key,type=Path,required=True)
    a=p.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
    reference=json.loads(a.reference.read_text());previous=json.loads((a.reference.parent.parent/'verification.json').read_text())
    assert reference['ok'] and previous['ok'] and reference['sha256']=='ee20c60372cd84d5955ea093a1ac9aed079d05d9ba134f6d8e8a848303fb8a65'
    fixture=a.fixture.read_bytes();assert previous['fixture_sha256']==hashlib.sha256(fixture).hexdigest()
    Lcd565Scene.quiet_frames=previous['quiet_frames'];Lcd565Scene.verify_lcd=True
    s.CASES['profile-training']={};s.encode=lambda cfg:fixture
    m=Lcd565Scene(a.bda,a.resources,a.output_dir,'profile-training',len(reference['frames']))
    m.rgb_reference=m.lcd_lookup;meta=m.meta;symbols=meta['symbols'];work=a.bda.resolve().parent
    assert meta['pc_only_training'] and meta['profile_mode']=='train'
    assert meta['mxu_isa']['ok'] and symbols['__gcov_info_end']-symbols['__gcov_info_start']==4
    for name in ('pal3_profile_export_all','pal3_profile_stream_bytes','pal3_profile_stream_name'):
        assert name in symbols,'Training linker must retain the externally invoked exporter graph: '+name
    assert symbols['pal3_profile_stream_bytes']!=symbols['pal3_profile_stream_name']
    assert not any(name.startswith('__gcov0.') and ('h1_bda_main' in name or 'h1_app_main' in name) for name in symbols)
    r=dict(ok=False,hardware_verified=False,kind='PC-only full ordinary game renderer profile; no native FPS claim',training_sha256=meta['sha256'],baseline_sha256=reference['sha256'],fixture_sha256=hashlib.sha256(fixture).hexdigest())
    error=None
    try:
        while not m.finished and time.monotonic()-m.started<900:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
            if hasattr(m,'between_model_runs'):m.between_model_runs()
        assert m.finished and m.uc.reg_read(UC_MIPS_REG_V0)==0
        assert m.hashes==reference['frames'],'Instrumented program changed a color/depth frame'
        assert m.verified_lcd_frames==len(reference['frames'])
        assert not m.allocations and not m.handles and not m.audio_active and not m.gui_active
        assert m.moving and m.released and not ({2,35}&m.physical_keys)
        m.verify_display_restored();r['game_display']=m.display_report()
        assert r['game_display']['actual_lcd16_reads']>0
        r['verified_frames']=len(m.hashes);r['frames']=m.hashes
        (a.output_dir/'game.log').write_text(m.log(),encoding='utf8')
        # All instrumented renderer calls have returned and normal game cleanup
        # is proven. Resume only the owned uninstrumented exporter in the model.
        stream=bytearray();filenames=[]
        def receive(uc,*_):
            address=uc.reg_read(UC_MIPS_REG_A0);size=uc.reg_read(UC_MIPS_REG_A1)
            assert size<=1024*1024 and 0x83c00020<=address and address+size<=symbols['__app_stack_top']
            stream.extend(m.read(address,size))
        def identify(uc,*_):
            address=uc.reg_read(UC_MIPS_REG_A0)
            assert 0x83c00020<=address<symbols['__app_stack_bottom']
            raw=m.read(address,4096).split(b'\0',1)[0];assert len(raw)<4096
            filename=Path(raw.decode('utf8')).resolve();filename.relative_to(work)
            assert filename.parent==work and filename.name.endswith('-renderer.gcda')
            filenames.append(str(filename))
        for name,hook in [('pal3_profile_stream_bytes',receive),('pal3_profile_stream_name',identify)]:
            m.uc.hook_add(UC_HOOK_CODE,hook,begin=symbols[name],end=symbols[name])
        stop=0x83fffffc;m.finished=False
        m.uc.reg_write(UC_MIPS_REG_SP,(symbols['__app_stack_top']-256)&~15)
        m.uc.reg_write(UC_MIPS_REG_RA,stop)
        if '_gp' in symbols:m.uc.reg_write(UC_MIPS_REG_GP,symbols['_gp'])
        pc=symbols['pal3_profile_export_all'];deadline=time.monotonic()+120
        while time.monotonic()<deadline:
            m.uc.emu_start(pc,stop,timeout=10_000_000,count=100_000_000)
            if hasattr(m,'between_model_runs'):m.between_model_runs()
            pc=m.uc.reg_read(UC_MIPS_REG_PC)
            if pc==stop:break
            assert pc!=0x80001ff0,'Exporter unexpectedly returned through the game entry'
        assert pc==stop
        word=lambda name:struct.unpack('<I',m.read(symbols[name],4))[0]
        assert word('pal3_profile_error')==word('pal3_profile_merge_calls')==0
        assert word('pal3_profile_units')==1 and word('pal3_profile_allocated')<=4096
        assert len(filenames)==1 and len(stream)>128
        assert not m.allocations and not m.handles;m.verify_display_restored()
        output=a.output_dir/'profile.stream';output.write_bytes(stream)
        r.update(ok=True,stream_bytes=len(stream),stream_sha256=hashlib.sha256(stream).hexdigest(),profile_files=filenames,export_units=1,export_allocated=word('pal3_profile_allocated'),export_merge_calls=0)
    except Exception as e:
        error=repr(e);r['error']=error
    finally:
        (a.output_dir/'verification.json').write_text(json.dumps(r,indent=2)+'\n')
        print(json.dumps({k:v for k,v in r.items() if k not in ('frames','game_display')}),flush=True)
    if error:raise RuntimeError(error)
if __name__=='__main__':main()
