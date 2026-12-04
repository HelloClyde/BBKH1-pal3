"""Re-extract the owner's movies as 480x272 baseline AVC with full-frame decode verification."""
from pathlib import Path
import argparse,ctypes,hashlib,json,os,re,shutil,struct,subprocess,sys,time,zlib
from concurrent.futures import ThreadPoolExecutor,as_completed
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pal3_convert import CpkArchive,LzoDecoder,locate_lzo
from pal3_storage import decode_storage_blob,encode_storage_blob
from pack_movie import MOVIE_HEADER,bink_dimensions
from build_assets import ENTRY_MOVIE,ManifestInput,decode_manifest_file_entries,upsert_manifest_entries,write_atomic

WIDTH,HEIGHT,FPS,VERSION=480,272,15,4
X264='aud=1:repeat-headers=1:keyint=30:scenecut=0:bframes=0:cabac=0:ref=1:weightp=0:no-deblock=1'
# Lookahead and adaptive quantization are encoder-only work. Keep the same
# one-reference, integer-motion, CAVLC I/P decoder feature set as ultrafast.
STORAGE_X264=(X264.replace('keyint=30','keyint=60')+
    ':aq-mode=1:aq-strength=0.8:dct-decimate=1:mbtree=1:rc-lookahead=40')

def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()

def run(command,**kwargs):
    done=subprocess.run([str(x) for x in command],stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=1200,**kwargs)
    if done.returncode:raise RuntimeError(done.stderr.decode('utf8',errors='replace')[-4000:])
    return done

def host_decoder(source,build):
    library=build/'h264bsd.dll'
    env=os.environ.copy();env['PATH']=r'C:\msys64\ucrt64\bin;'+env.get('PATH','')
    run([r'C:\msys64\ucrt64\bin\gcc.exe','-shared','-O3',*[p for p in sorted(source.glob('*.c'))],'-o',library],env=env)
    lib=ctypes.CDLL(str(library));lib.h264bsdAlloc.restype=ctypes.c_void_p
    lib.h264bsdInit.argtypes=[ctypes.c_void_p,ctypes.c_uint32]
    lib.h264bsdDecode.argtypes=[ctypes.c_void_p,ctypes.c_void_p,ctypes.c_uint32,ctypes.POINTER(ctypes.c_void_p),ctypes.POINTER(ctypes.c_uint32),ctypes.POINTER(ctypes.c_uint32)]
    lib.h264bsdShutdown.argtypes=lib.h264bsdFree.argtypes=[ctypes.c_void_p]
    return lib

def movie_crop(ffmpeg,path,width,height,log):
    # Only remove symmetric, baked-in 16:9 letterboxing from a 4:3 stream.
    # The union covers every decoded frame, including titles and captions.
    if abs(width*3-height*4)>4:return [width,height,0,0]
    done=run([ffmpeg,'-hide_banner','-threads','2','-i',path,'-an','-vf','cropdetect=limit=24:round=2:reset=0','-f','null','-'])
    log.write_bytes(done.stderr)
    rects=[tuple(map(int,m)) for m in re.findall(rb'crop=(\d+):(\d+):(\d+):(\d+)',done.stderr)]
    rects=[(w,h,x,y) for w,h,x,y in rects if w>0 and h>0 and x+w<=width and y+h<=height]
    if not rects:return [width,height,0,0]
    x=min(r[2] for r in rects);y=min(r[3] for r in rects)
    right=max(r[2]+r[0] for r in rects);bottom=max(r[3]+r[1] for r in rects)
    w,h=right-x,bottom-y
    if x==0 and w==width and abs(h*16-w*9)<=32 and abs(y-(height-bottom))<=4 and y>=8:
        return [w,h,x,y]
    return [width,height,0,0]

def convert_one(item,ffmpeg,work,output,lib,crf,profile_sha256,decoder_sha256,x264_parameters=X264,*,preserve_frame=False):
    name,source,source_sha,old_frames=item;begin=time.monotonic()
    job=work/name;job.mkdir(exist_ok=True)
    target=output/'movie'/f'{name}.p3v';report=job/'verification.json'
    if report.exists() and target.exists():
        saved=json.loads(report.read_text(encoding='utf8'))
        if (saved.get('ok') and saved.get('source_sha256')==source_sha and saved.get('crf')==crf
            and saved.get('preserve_frame',False)==preserve_frame
            and saved.get('profile_sha256')==profile_sha256 and saved.get('decoder_sha256')==decoder_sha256
            and saved.get('video_sha256')==sha(target)):
            print(f'CURRENT {name}',flush=True);return saved
    width,height=bink_dimensions(source.read_bytes())
    crop=[width,height,0,0] if preserve_frame else movie_crop(ffmpeg,source,width,height,job/'cropdetect.log')
    filt=(f'crop={crop[0]}:{crop[1]}:{crop[2]}:{crop[3]},fps={FPS},'
          'scale=480:272:force_original_aspect_ratio=decrease:force_divisible_by=2:flags=lanczos:out_range=tv:out_color_matrix=bt601,'
          'pad=480:272:(ow-iw)/2:(oh-ih)/2,setsar=1')
    encoded=job/'video.h264'
    run([ffmpeg,'-v','error','-threads','2','-filter_threads','1','-i',source,'-an','-vf',filt,
         '-c:v','libx264','-threads','2','-preset','ultrafast','-tune','fastdecode','-crf',crf,
         '-profile:v','baseline','-level:v','2.1','-pix_fmt','yuv420p','-color_range','tv',
         '-x264-params',x264_parameters,'-f','h264','-y',encoded])
    raw=encoded.read_bytes();starts=[m.start() for m in re.finditer(b'\x00\x00\x00\x01\x09',raw)]
    assert starts and starts[0]==0,(name,'AUD framing')
    aus=[raw[a:b] for a,b in zip(starts,starts[1:]+[len(raw)])]
    assert abs(len(aus)-old_frames)<=1,(name,len(aus),old_frames)
    max_frame=max(map(len,aus));assert 0<max_frame<=WIDTH*HEIGHT*2
    reference=run([ffmpeg,'-v','error','-threads','2','-i',encoded,'-an','-pix_fmt','yuv420p','-f','framemd5','-']).stdout
    (job/'reference.framemd5').write_bytes(reference)
    ref=[line.split(b',')[-1].strip().decode() for line in reference.splitlines() if line and not line.startswith(b'#')]
    assert len(ref)==len(aus),(name,'reference frame count')
    decoder=lib.h264bsdAlloc();assert decoder and lib.h264bsdInit(decoder,1)==0
    decoded_hash=hashlib.sha256()
    try:
        for i,au in enumerate(aus):
            data=ctypes.create_string_buffer(au+b'\0'*32);picture=ctypes.c_void_p();w=ctypes.c_uint32();h=ctypes.c_uint32()
            status=lib.h264bsdDecode(decoder,data,len(au),ctypes.byref(picture),ctypes.byref(w),ctypes.byref(h))
            assert status==1 and (w.value,h.value)==(WIDTH,HEIGHT),(name,i,status,w.value,h.value)
            yuv=ctypes.string_at(picture.value,WIDTH*HEIGHT*3//2)
            assert hashlib.md5(yuv).hexdigest()==ref[i],(name,i,'decoder mismatch')
            decoded_hash.update(yuv)
    finally:
        lib.h264bsdShutdown(decoder);lib.h264bsdFree(decoder)
    body=b''.join(struct.pack('<I',len(au))+au for au in aus)
    video=MOVIE_HEADER.pack(b'P3V\0',VERSION,64,WIDTH,HEIGHT,FPS,1,len(aus),max_frame,zlib.crc32(body)&0xffffffff,0,bytes.fromhex(source_sha))+body
    write_atomic(target,video)
    result=dict(ok=True,name=name,source_sha256=source_sha,source_dimensions=[width,height],source_crop=crop,preserve_frame=preserve_frame,
        dimensions=[WIDTH,HEIGHT],codec='H.264 constrained baseline / CAVLC / I+P / one reference / deblock off',
        preset='ultrafast',crf=crf,x264_parameters=x264_parameters,fps=FPS,frames=len(aus),old_frames=old_frames,max_access_unit_bytes=max_frame,
        video_bytes=len(video),video_sha256=hashlib.sha256(video).hexdigest(),all_frames_match_ffmpeg=True,
        decoded_yuv_sha256=decoded_hash.hexdigest(),profile_sha256=profile_sha256,decoder_sha256=decoder_sha256,
        seconds=round(time.monotonic()-begin,2))
    report.write_text(json.dumps(result,indent=2)+'\n',encoding='utf8')
    print(json.dumps(dict(name=name,frames=len(aus),bytes=len(video),crop=crop,seconds=result['seconds'])),flush=True)
    return result

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--install',type=Path,required=True)
    p.add_argument('--base',type=Path,default=ROOT/'build/resources-combat-ui/PAL3')
    p.add_argument('--output',type=Path,default=ROOT/'build/resources-movie480/PAL3')
    p.add_argument('--work',type=Path,default=ROOT/'build/movie480-transcode')
    p.add_argument('--report',type=Path,default=ROOT/'build/reports/movies480-extraction.json')
    p.add_argument('--decoder-source',type=Path,default=ROOT/'src/h264bsd')
    p.add_argument('--ffmpeg',type=Path,default=Path(r'D:\Program Files\ffmpeg-5.1.2-essentials_build\bin\ffmpeg.exe'))
    p.add_argument('--jobs',type=int,default=2);p.add_argument('--crf',type=int,default=23)
    p.add_argument('--storage-profile',choices=('original','compact'),default='original',
                   help='compact improves encoder allocation without adding decoder features')
    args=p.parse_args();base=args.base.resolve();output=args.output.resolve();work=args.work.resolve()
    assert base!=output and output.is_relative_to(ROOT/'build') and 1<=args.jobs<=4
    output.mkdir(parents=True,exist_ok=True);work.mkdir(parents=True,exist_ok=True)
    for source in base.rglob('*'):
        if not source.is_file() or source.relative_to(base).parts[0]=='movie':continue
        target=output/source.relative_to(base)
        if target.exists():continue
        target.parent.mkdir(parents=True,exist_ok=True)
        if source.name in ('manifest.p3m','PAL3.PAK','PAL3.PAK.LST'):shutil.copy2(source,target)
        else:os.link(source,target)
    (output/'movie').mkdir(exist_ok=True)
    original_manifest=(base/'manifest.p3m').read_bytes();entries=decode_manifest_file_entries(original_manifest)
    decoder=LzoDecoder(locate_lzo(None));archives=[CpkArchive(args.install/'movie'/name,decoder) for name in ('movie.cpk','movie_end.cpk')]
    sources=work/'sources';sources.mkdir(exist_ok=True);items=[];old_bytes=0
    for relative,(kind,size,digest) in sorted(entries.items()):
        if kind!=ENTRY_MOVIE:continue
        name=Path(relative).stem;key=f'movie/{name}.bik';archive=next(a for a in archives if key in a.entries)
        source=archive.read(key);source_sha=hashlib.sha256(source).hexdigest();path=sources/f'{name}.bik'
        if not path.exists() or sha(path)!=source_sha:write_atomic(path,source)
        with (base/relative).open('rb') as f:header=MOVIE_HEADER.unpack(f.read(64))
        items.append((name,path,source_sha,header[7]));old_bytes+=size
    assert len(items)==52,len(items)
    x264_parameters=STORAGE_X264 if args.storage_profile=='compact' else X264
    profile_sha256=hashlib.sha256((sha(Path(__file__))+sha(args.ffmpeg)+x264_parameters+str(args.crf)).encode()).hexdigest()
    decoder_sha256=hashlib.sha256(b''.join(f.read_bytes() for f in sorted(args.decoder_source.iterdir()) if f.suffix in ('.c','.h'))).hexdigest()
    lib=host_decoder(args.decoder_source,work);results=[]
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures=[pool.submit(convert_one,x,args.ffmpeg,work,output,lib,args.crf,profile_sha256,decoder_sha256,x264_parameters) for x in items]
        for future in as_completed(futures):results.append(future.result())
    replacements=[ManifestInput(ENTRY_MOVIE,f'movie/{r["name"]}.p3v',(output/'movie'/f'{r["name"]}.p3v').read_bytes()) for r in results]
    manifest=upsert_manifest_entries(original_manifest,replacements)
    write_atomic(output/'manifest.p3m',encode_storage_blob(manifest))
    report=dict(ok=True,base=str(base),output=str(output),base_manifest_sha256=sha(base/'manifest.p3m'),
        base_bundle_sha256=sha(base/'PAL3.PAK'),manifest_sha256=sha(output/'manifest.p3m'),bundle_sha256=sha(output/'PAL3.PAK'),
        movie_count=len(results),total_frames=sum(x['frames'] for x in results),old_movie_bytes=old_bytes,
        movie_bytes=sum(x['video_bytes'] for x in results),dimensions=[WIDTH,HEIGHT],format_version=VERSION,
        all_frames_match_ffmpeg=all(x['all_frames_match_ffmpeg'] for x in results),
        original_cpk_sha256={a.path.name:sha(a.path) for a in archives},
        ffmpeg=str(args.ffmpeg),storage_profile=args.storage_profile,x264_parameters=x264_parameters,crf=args.crf,profile_sha256=profile_sha256,decoder_sha256=decoder_sha256,
        results=sorted(results,key=lambda x:x['name']),hardware_verified=False)
    args.report.parent.mkdir(parents=True,exist_ok=True);args.report.write_text(json.dumps(report,indent=2)+'\n',encoding='utf8')
    print(json.dumps({k:v for k,v in report.items() if k!='results'}),flush=True)

if __name__=='__main__':main()
