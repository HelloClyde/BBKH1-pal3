"""Convert owned retail Bink effect tasks into blocking H1 battle movies.

The task resource prefix and numeric suffix come from FlexEffect; no item IDs
or movie-to-effect mappings are embedded in the game. Every AVC frame is
checked against FFmpeg by the production decoder before updating the manifest.
"""
from pathlib import Path
import argparse,hashlib,json,math,struct,sys,zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from pal3_formats import CpkArchive,LzoDecoder
from pal3_convert import locate_lzo
from pal3_effect_retail import decode_retail_member,read_retail_database,combo_tracks,CLASS_BY_CRC
from pal3_pack import build_pack,SectionPayload
from build_assets import ManifestInput,ENTRY_AUDIO,ENTRY_MOVIE,upsert_manifest_entries
from build_music_addon import merge_sidecar
from pack_audio import encode_audio_pcm,AUDIO_SAMPLE_RATE
from reencode_movies480 import convert_one,host_decoder,run,sha,STORAGE_X264

def movie_tasks(database):
    rows=[]
    for group in database.groups:
        try:tracks=combo_tracks(database,0,root_group=group.index)
        except ValueError:continue
        binks=[t for t in tracks if CLASS_BY_CRC[t.effect.class_crc]=='bink']
        if not binks:continue
        if len(tracks)!=1 or len(binks)!=1 or len(binks[0].tasks)!=1:
            raise ValueError(f'unsupported mixed Bink schedule {group.index}')
        track=binks[0];task=track.tasks[0];suffix=task.values[0]
        if suffix!=int(suffix) or task.modify_last or task.required_loops:
            raise ValueError(f'unsupported Bink task {group.index}')
        source=f'{track.effect.resource_name}{int(suffix)}.bik'.replace('\\','/').lower()
        rows.append((group.index,source,math.ceil((track.offset_seconds+task.start_time)*30),
            math.ceil((track.offset_seconds+task.end_time)*30)))
    return rows

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('install','base','output','work'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--ffmpeg',type=Path,default=Path(r'D:\Program Files\ffmpeg-5.1.2-essentials_build\bin\ffmpeg.exe'))
    a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True);a.work.mkdir(parents=True,exist_ok=True)
    lzo=LzoDecoder(locate_lzo(None));base=CpkArchive(a.install/'basedata/basedata.cpk',lzo)
    data=decode_retail_member(base.read('cbdata/flexeff.data'),lzo);database=read_retail_database(data)
    movies=CpkArchive(a.install/'movie/movie.cpk',lzo)
    lib=host_decoder(ROOT/'src/h264bsd',a.work)
    profile=sha(Path(__file__));decoder=hashlib.sha256(b''.join(x.read_bytes()for x in sorted((ROOT/'src/h264bsd').glob('*.[ch]')))).hexdigest()
    entries=[];files={};report=[]
    (a.output/'movie').mkdir(exist_ok=True);(a.output/'audio/movie').mkdir(parents=True,exist_ok=True)
    for group,source,start,end in movie_tasks(database):
        raw=movies.read(source);name=Path(source).stem;src=a.work/(name+'.bik');src.write_bytes(raw)
        frames=struct.unpack_from('<I',raw,8)[0];num,den=struct.unpack_from('<II',raw,28)
        result=convert_one((name,src,hashlib.sha256(raw).hexdigest(),round(frames*15*den/num)),
            a.ffmpeg,a.work,a.output,lib,23,profile,decoder,STORAGE_X264,preserve_frame=True)
        pcm=run([a.ffmpeg,'-v','error','-i',src,'-vn','-ac','1','-ar',AUDIO_SAMPLE_RATE,'-f','s16le','-']).stdout
        audio=encode_audio_pcm(pcm);audio_name=f'audio/movie/{name}.p3w';(a.output/audio_name).write_bytes(audio)
        video_name=f'movie/{name}.p3v';video=(a.output/video_name).read_bytes()
        clip=struct.pack('<4I',8,group,0,max(start+1,end));info=struct.pack('<16sI',name.encode('ascii'),start)
        crc=zlib.crc32(info,zlib.crc32(clip));sections=[SectionPayload(0x20015,clip,1,16),
            SectionPayload(0x20030,info,1,20),SectionPayload(0x20022,struct.pack('<I',crc),1,4)]
        path=f'retail/effects/{group}.p3i';blob=build_pack(b'P3I\0',sections,hashlib.sha256(data+raw).digest());files[path]=blob
        entries.extend((ManifestInput(6,path,blob),ManifestInput(ENTRY_MOVIE,video_name,video),ManifestInput(ENTRY_AUDIO,audio_name,audio)))
        report.append(dict(group=group,source=source,start_tick=start,end_tick=end,video=result,audio_bytes=len(audio)))
    if len(report)!=7:raise ValueError(f'expected seven retail Bink effects, got {len(report)}')
    manifest=(a.base/'manifest.p3m').read_bytes();merge_sidecar(a.base,manifest,files,a.output,raw_members=files)
    (a.output/'manifest.p3m').write_bytes(upsert_manifest_entries(manifest,entries))
    (a.work/'verification.json').write_text(json.dumps(dict(ok=True,groups=report),ensure_ascii=False,indent=2),encoding='utf8')
    print(json.dumps(dict(ok=True,groups=len(report),output=str(a.output))))
if __name__=='__main__':main()
