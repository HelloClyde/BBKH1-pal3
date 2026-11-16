"""Verify production AVC playback against an independent scalar RGB reference."""
from pathlib import Path
import argparse,ctypes,hashlib,json,os,re,shutil,struct,subprocess,sys,time,zlib
from gameplay_mips import Pal3Machine,ROOT,PREFIX
from clock_game_mips import ClockRegisterModel
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pack_movie import MOVIE_HEADER,encode_movie

def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()

def access_units(data):
    result=[];pos=64
    while pos<len(data):
        size=struct.unpack_from('<I',data,pos)[0];pos+=4;result.append(data[pos:pos+size]);pos+=size
    assert pos==len(data);return result

def mini(original,aus):
    header=list(MOVIE_HEADER.unpack_from(original));body=b''.join(struct.pack('<I',len(x))+x for x in aus)
    header[7]=len(aus);header[8]=max(map(len,aus));header[9]=zlib.crc32(body)&0xffffffff
    return MOVIE_HEADER.pack(*header)+body

def make_fixtures(resources,out):
    root=out/'resources/PAL3';(root/'movie').mkdir(parents=True,exist_ok=True)
    for name in ('manifest.p3m','PAL3.PAK'):
        target=root/name
        if not target.exists():os.link(resources/name,target)
    cases=[]
    for p in sorted((resources/'movie').glob('*.p3v')):
        target=root/'movie'/p.name
        if not target.exists():os.link(p,target)
        cases.append(dict(name=p.stem,flags=0,steps=2,source=p.name,reference=access_units(p.read_bytes())[:3]))
    assert len(cases)==52
    for i,name in enumerate(('pal3op','end1','end3','end5','m01','m06')):
        source=resources/'movie'/f'{name}.p3v'
        if not source.exists():
            source=sorted((resources/'movie').glob('*.p3v'))[10+i]
        original=source.read_bytes();aus=access_units(original);middle=len(aus)//2
        ids=[j for j in range(middle+1) if any((m[1][0]&31)==5 for m in re.finditer(b'\x00\x00(?:\x00)?\x01(.)',aus[j]))]
        start=ids[-1] if ids else 0;sample=aus[start:start+6];test_name=f'avc_mid_{i:02d}'
        (root/'movie'/f'{test_name}.p3v').write_bytes(mini(original,sample))
        cases.append(dict(name=test_name,flags=1,steps=len(sample),source=source.name,start_frame=start,reference=sample))
    original=(resources/'movie/pal3op.p3v').read_bytes();short=mini(original,access_units(original)[:3])
    for name,flags,data in (('avc_skip',16,short),('avc_badcrc',8,short),('avc_badheader',4,short),('avc_badnal',4,short)):
        if name=='avc_badcrc':data=bytearray(data);data[24]^=1;data=bytes(data)
        if name=='avc_badheader':data=bytearray(data);data[8:10]=b'\0\0';data=bytes(data)
        if name=='avc_badnal':data=mini(original,[b'\xff'])
        (root/'movie'/f'{name}.p3v').write_bytes(data)
        reference=[] if flags&4 else access_units(short)[:1] if flags&16 else access_units(short)
        cases.append(dict(name=name,flags=flags,steps=3,source='pal3op.p3v',reference=reference))
    legacy=encode_movie(struct.pack('<H',0xf800)*(88*50*3),bytes(32),88,50)
    (root/'movie/legacy_rgb.p3v').write_bytes(legacy)
    cases.append(dict(name='legacy_rgb',flags=2,steps=2,source='synthetic legacy RGB332',reference=[]))
    (root/'movie/cases.lst').write_bytes(struct.pack('<I',len(cases))+b''.join(struct.pack('<16sII',c['name'].encode(),c['flags'],c['steps']) for c in cases))
    return root,cases

def reference_hashes(cases,out):
    dll=out/'reference.dll';source=ROOT/'src/h264bsd'
    env=os.environ.copy();env['PATH']=r'C:\msys64\ucrt64\bin;'+env.get('PATH','')
    subprocess.run([r'C:\msys64\ucrt64\bin\gcc.exe','-shared','-O3',*[str(x) for x in sorted(source.glob('*.c'))],str(ROOT/'tools/movie_reference.c'),'-o',str(dll)],check=True,env=env)
    lib=ctypes.CDLL(str(dll));lib.h264bsdAlloc.restype=ctypes.c_void_p
    lib.h264bsdInit.argtypes=[ctypes.c_void_p,ctypes.c_uint32]
    lib.h264bsdDecode.argtypes=[ctypes.c_void_p,ctypes.c_void_p,ctypes.c_uint32,ctypes.POINTER(ctypes.c_void_p),ctypes.POINTER(ctypes.c_uint32),ctypes.POINTER(ctypes.c_uint32)]
    lib.h264bsdShutdown.argtypes=lib.h264bsdFree.argtypes=[ctypes.c_void_p]
    lib.pal3_movie_reference_rgb565.argtypes=[ctypes.c_void_p,ctypes.c_void_p,ctypes.c_uint32,ctypes.c_uint32]
    for case in cases:
        aus=case.pop('reference');case['expected_rgb565_sha256']=None
        if not aus:continue
        decoder=lib.h264bsdAlloc();assert lib.h264bsdInit(decoder,1)==0
        try:
            for au in aus:
                data=ctypes.create_string_buffer(au+b'\0'*32);pic=ctypes.c_void_p();w=ctypes.c_uint32();h=ctypes.c_uint32()
                assert lib.h264bsdDecode(decoder,data,len(au),ctypes.byref(pic),ctypes.byref(w),ctypes.byref(h))==1
            rgb=ctypes.create_string_buffer(480*272*2);lib.pal3_movie_reference_rgb565(pic,rgb,480,272)
            case['expected_rgb565_sha256']=hashlib.sha256(rgb.raw).hexdigest()
        finally:lib.h264bsdShutdown(decoder);lib.h264bsdFree(decoder)

class MovieMachine(ClockRegisterModel,Pal3Machine):
    def __init__(self,*a,cases,**kw):self.cases=cases;self.rows=[];super().__init__(*a,**kw)
    def event(self,code,key,*a):
        step=struct.unpack('<I',self.read(self.meta['symbols']['pal3_movie_probe_step'],4))[0]
        if step>len(self.rows):
            record=dict(self.cases[step-1]);record['state']=list(struct.unpack('<10I',self.read(self.meta['symbols']['pal3_movie_probe_cases']+(step-1)*40,40)))
            if record['expected_rgb565_sha256']:
                pixels=struct.unpack('<I',self.read(self.meta['symbols']['pal3_movie_probe_pixels'],4))[0]
                record['rgb565_sha256']=hashlib.sha256(self.read(pixels,480*272*2)).hexdigest()
                assert record['rgb565_sha256']==record['expected_rgb565_sha256'],record['name']
            self.rows.append(record)
            if record['name'].startswith('avc_mid_'):self.capture(record['name'])
        self.word(code,-1);self.word(key,-1);return 0

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--resources',type=Path,default=ROOT/'build/resources-movie480/PAL3')
    p.add_argument('--output-dir',type=Path,default=ROOT/'build/movie480-codec-mips')
    args=p.parse_args();out=args.output_dir.resolve();out.mkdir(parents=True,exist_ok=True)
    root,cases=make_fixtures(args.resources.resolve(),out);reference_hashes(cases,out)
    command=[sys.executable,str(ROOT/'tools/build.py'),'--output-dir',str(out),'--no-dist']
    for source in sorted((ROOT/'src').glob('*.c')):
        if source.name not in ('main.c','platform_bbk.c'):command+=['--source',str(source)]
    command+=['--source',str(ROOT/'platform/tests/movie_codec_probe.c')];subprocess.run(command,check=True)
    m=MovieMachine(out/'H1PAL3.bda',root,out,'fixture',100,cases=cases);failure=None
    # This probe exercises clock/PCM integration with an explicit opt-in.
    from clock_settings_mips import config_file,config_path
    m.files[config_path()]=config_file(2)
    try:
        while not m.finished and time.monotonic()-m.started<600:
            m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=20_000_000,count=0)
        result=struct.unpack('<I',m.read(m.meta['symbols']['pal3_movie_probe_result'],4))[0]
        assert m.finished and result==0x600d,('check',result,len(m.rows))
        assert m.uc.reg_read(UC_MIPS_REG_V0)==0 and len(m.rows)==len(cases)
        clock=list(struct.unpack('<52I',m.read(m.meta['symbols']['h1_clock_stats'],208)))
        assert clock[2:4]==[2,0] and clock[8:19]==clock[41:52]
        # This fixture installs only A:. The production drive selector probes
        # B:'s manifest first, then commits to A: when that manifest is absent.
        unexpected_missing=[name for name in m.missing if name.lower()!=('B'+PREFIX[1:]+'manifest.p3m').lower()]
        assert not m.allocations and not m.handles and not m.gui_active and not unexpected_missing,unexpected_missing
    except Exception as e:failure=f'{type(e).__name__}: {e}; pc=0x{m.uc.reg_read(UC_MIPS_REG_PC):08x}'
    report=dict(ok=failure is None,error=failure,sha256=m.meta['sha256'],manifest_sha256=sha(args.resources/'manifest.p3m'),
        bundle_sha256=sha(args.resources/'PAL3.PAK'),checks=struct.unpack('<I',m.read(m.meta['symbols']['pal3_movie_probe_checks'],4))[0],
        real_movies_checked=sum(c['flags']==0 for c in m.rows),all_case_pixels_match=all(c.get('rgb565_sha256')==c.get('expected_rgb565_sha256') for c in m.rows),
        cases=m.rows,snapshots=m.snapshots,leaked_allocations=len(m.allocations),leaked_handles=len(m.handles),
        instruction_counter_enabled=False,per_call_timeout_seconds=20,hardware_verified=False,seconds=time.monotonic()-m.started,
        modeled_clock_registers_restored=bool(m.finished and m.clock_writes),
        missing_paths=m.missing,gui_active=m.gui_active,finished=m.finished,return_code=m.uc.reg_read(UC_MIPS_REG_V0),
        mxu_operations=m.mxu['operations'],mxu_calls=m.mxu['calls'],
        open_handles={str(handle):list(row[:2]) for handle,row in m.handles.items()})
    (out/'verification.json').write_text(json.dumps(report,indent=2)+'\n');(out/'probe.log').write_text(m.log(),encoding='utf8')
    print(json.dumps({k:v for k,v in report.items() if k not in ('cases','snapshots')}),flush=True)
    if failure:raise SystemExit(1)

if __name__=='__main__':main()
