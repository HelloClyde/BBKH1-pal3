#!/usr/bin/env python3
"""Bake the owner's original ten combo visual submissions; never ship x86 code."""
from __future__ import annotations
import argparse, hashlib, io, json, math, struct, sys, zlib
from pathlib import Path
from collections import Counter
sys.path.insert(0, str(Path(__file__).resolve().parent / 'legacy_assets'))
from PIL import Image
import lz4.block
from pal3_convert import locate_lzo
from pal3_formats import CpkArchive, LzoDecoder
from pal3_effect_retail import *
from pal3_effect_bake import OriginalVisualSampler
from pal3_pack import build_pack, parse_pack, SectionPayload, MAGIC_COMBAT
from pal3_storage import decode_storage_blob
from pal3_original_schedule import OriginalGroupSchedule

QUAD = struct.Struct('<HHI12i4h')

def texture_name(name):
    name = name.replace('\\','/').lower()
    return name[:-4]+'.dds' if name.endswith(('.tga','.bmp')) else name

def quantize(value, factor, label):
    result = round(value*factor)
    minimum,maximum = (-2147483648,2147483647) if label=='world coordinate' else (-32768,32767)
    if not minimum <= result <= maximum:
        raise ValueError(f'{label} out of loss-bounded int16 range: {value}')
    return result

def bake_one(combo, database, decoded, args, archive):
    tracks = combo_tracks(database, combo)
    supported = set(OriginalVisualSampler.FUNCTIONS)
    duration = max(t.offset_seconds+max((x.end_time for x in t.tasks),default=0) for t in tracks)
    manager = OriginalGroupSchedule(args.runtime,args.install/'gbengine.dll',decoded)
    sampler = manager.visual
    track_by_key={(t.group_id,t.object_index,tuple(t.offset)):t for t in tracks}
    # Control classes are handled by exact separately sampled camera/action tracks.
    unexpected = {CLASS_BY_CRC[t.effect.class_crc] for t in tracks}-supported-{'callback','camera','action','time','quake'}
    if unexpected: raise ValueError(f'unhandled original classes {unexpected}')
    frames, data, sounds = bytearray(), bytearray(), []
    textures, texture_indices = [], {}
    total, maximum = 0,0
    active_frames = Counter()
    def capture_frame(manager,row):
        nonlocal total,maximum
        tick=row['tick']
        packed_quads = bytearray()
        sounds.extend((tick,name)for name in sampler.sounds)
        for obj in manager.slot_objects:
            record=manager.by_object[obj]
            if record['class_name'] not in supported or record['class_name']=='audio':continue
            track=track_by_key[(record['group_id'],record['object_index'],tuple(record['origin']))]
            sampler.track=track
            sampler.captured=[]
            sampler.cpu.call(manager.functions[record['class_name']][6],obj)
            quads=sampler.captured
            if quads:active_frames[record['class_name']]+=1
            for q in quads:
                name = texture_name(q.resource_name)
                if name not in texture_indices:
                    texture_indices[name] = len(textures)
                    textures.append(name)
                flags = int(q.billboard) | (int(q.additive)<<1) | (int(q.ignore_z)<<2)
                if CLASS_BY_CRC[track.effect.class_crc]=='particle': flags |= 8
                packed_quads.extend(QUAD.pack(texture_indices[name],flags,q.color,
                    *(quantize(v,16,'world coordinate') for v in q.vertices),
                    *(quantize(v,4096,'atlas coordinate') for v in q.uv)))
        n = len(packed_quads)//QUAD.size
        maximum = max(maximum,n);total += n
        compressed = lz4.block.compress(bytes(packed_quads),store_size=False,mode='high_compression',compression=9) if n else b''
        frames.extend(struct.pack('<4I',len(data),len(compressed),n,zlib.crc32(packed_quads)))
        data.extend(compressed)
        if tick%90==0: print(f'combo {combo}: {tick} frames, peak {maximum} quads',flush=True)
    clock,records=manager.run_clock(combo,duration,capture_frame)
    count=len(clock);real_duration=clock[-1]['real_seconds']
    metadata,pixels,alpha = bytearray(),bytearray(),bytearray()
    sources = []
    for name in textures:
        source = archive.read(name)
        with Image.open(io.BytesIO(source)) as opened: image=opened.convert('RGBA')
        width,height = image.size
        # Keep the original atlas dimensions; only RGB precision changes to H1 RGB565.
        metadata.extend(struct.pack('<6I',width,height,len(pixels)//2,len(alpha),0,0))
        for red,green,blue,a in image.getdata():
            pixels.extend(struct.pack('<H',((red&248)<<8)|((green&252)<<3)|(blue>>3)))
            alpha.append(a)
        sources.append({'path':name,'sha256':hashlib.sha256(source).hexdigest(),'width':width,'height':height})
    sound_data=b''.join(struct.pack('<I12s',tick,name.encode('ascii')) for tick,name in sounds)
    metadata_crc=zlib.crc32(frames+metadata+pixels+alpha+sound_data)
    info=struct.pack('<8I',combo,30,count,maximum,len(textures),QUAD.size,1,metadata_crc)
    chunks=[SectionPayload(0x70012,info,1,32),SectionPayload(0x70013,frames,count,16),
        SectionPayload(0x70014,data,len(data),1),SectionPayload(0x70015,metadata,len(textures),24),
        SectionPayload(0x70016,pixels,len(pixels)//2,2),SectionPayload(0x70017,alpha,len(alpha),1),
        SectionPayload(0x70018,sound_data,len(sounds),16)]
    digest=hashlib.sha256(decoded+b''.join(bytes.fromhex(s['sha256']) for s in sources)).digest()
    output=args.output/'combat'/f'perf{combo}.p3b';output.parent.mkdir(parents=True,exist_ok=True)
    blob=build_pack(MAGIC_COMBAT,chunks,digest);output.write_bytes(blob)
    report={'combo_id':combo,'game_seconds':duration,'real_seconds':real_duration,'frame_count':count,
        'maximum_quads':maximum,'total_quad_submissions':total,'quad_stride':QUAD.size,
        'peak_decoded_frame_bytes':maximum*QUAD.size,'packed_bytes':len(blob),'sha256':hashlib.sha256(blob).hexdigest(),
        'sources':sources,'sounds':sounds,'visual_class_active_track_frames':dict(active_frames),
        'position_quantization':'nearest 1/16 original world unit','uv_quantization':'nearest 1/4096',
        'texture_conversion':'original atlas dimensions; RGB565 plus original 8-bit alpha',
        'source_runtime_sha256':hashlib.sha256(args.runtime.read_bytes()).hexdigest()}
    report['scheduling']='Original 4CE340/4CDB70/4C2F30 manager and callback activation; absolute game clock; original class schedulers'
    (args.reports/f'combo-{combo}.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf8')
    return report

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--install',type=Path,default=Path(r'D:\Program Files (x86)\Steam\steamapps\common\PAL3'))
    project=Path(__file__).resolve().parents[1]
    p.add_argument('--runtime',type=Path,default=project/'build/reports/original-effect-research/pal3-full-runtime.bin')
    p.add_argument('--output',type=Path,default=project/'build/resources/PAL3')
    p.add_argument('--reports',type=Path,default=project/'build/reports/original-performances')
    p.add_argument('--combo',type=int,nargs='*',default=list(COMBO_ROOTS))
    p.add_argument('--index-only',action='store_true')
    args=p.parse_args();args.reports.mkdir(parents=True,exist_ok=True)
    lzo=LzoDecoder(locate_lzo(None));archive=CpkArchive(args.install/'basedata/basedata.cpk',lzo)
    decoded=decode_retail_member(archive.read('cbdata/flexeff.data'),lzo)
    database=read_retail_database(decoded)
    if not args.index_only:
        for combo in args.combo:
            report=bake_one(combo,database,decoded,args,archive)
            print(f"complete {combo}: {report['packed_bytes']} bytes / {report['maximum_quads']} max quads",flush=True)
    index=bytearray()
    reports=[]
    for combo in COMBO_ROOTS:
        path=args.reports/f'combo-{combo}.json'
        if path.exists():
            r=json.loads(path.read_text(encoding='utf8'));reports.append(r)
            index.extend(struct.pack('<4I',combo,r['frame_count'],r['maximum_quads'],r['packed_bytes']))
    (args.reports/'performance-index.bin').write_bytes(index)
    (args.reports/'summary.json').write_text(json.dumps(reports,ensure_ascii=False,indent=2),encoding='utf8')
    print(f'{len(reports)}/10 performance reports. Canonical combat pack and PAL3.PAK untouched.',flush=True)
if __name__=='__main__':main()
