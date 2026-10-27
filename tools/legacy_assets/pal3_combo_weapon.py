"""Extract equipped weapon models and original MV3 export-node matrices.

The matrix sampler executes gbengine 0x1000ada0, including its original
quaternion interpolation and handedness; no alternate skeletal convention.
"""
from pathlib import Path
import argparse, hashlib, io, json, struct
from pal3_formats import Reader, read_pol
from pal3_original_effect_cpu import OriginalEffectCPU
from pal3_pack import SectionPayload

BONE_SECTION = 0x7001b
WEAPON_SECTION = 0x7001c
BLADE_POINT_SECTION = 0x7001d
FRAME_TIME_SECTION = 0x7001f
BLADE_POINT = struct.Struct('<HBBI3i')
BONE = struct.Struct('<HHHBB12i')
WEAPON = struct.Struct('<IHBB')
FRAME_TIME = struct.Struct('<4H')


def vertex_frame_times(data):
    """Read the authored native times discarded by the general MV3 converter."""
    r=Reader(data)
    if r.read(4)!=b'MV3\0':raise ValueError('not MV3')
    version,duration,textures,nodes,models,actions=r.unpack('6I')
    r.read(actions*20)
    for _ in range(nodes):
        r.read(68);r.read(r.u32()*68)
    for _ in range(textures):
        r.read(68)
        for _ in range(4):r.sized_string()
    result=None
    for _ in range(models):
        r.read(64);vertices=r.u32();r.read(24);times=[]
        for _ in range(r.u32()):
            times.append(r.u32());r.read(vertices*8)
        if result is not None and result!=times:raise ValueError('MV3 model clocks differ')
        result=times
        r.read(r.u32()*8)
        for _ in range(r.u32()):
            r.u32();r.read(r.u32()*12);r.read(r.u32()*4)
    if r.position!=len(data) or not result or result[0]!=0 or any(a>=b for a,b in zip(result,result[1:])):
        raise ValueError('invalid original vertex frame times')
    return result


def export_nodes(data):
    r = Reader(data)
    if r.read(4) != b'MV3\0': raise ValueError('not MV3')
    version, duration, textures, count, models, actions = r.unpack('6I')
    r.read(actions*20)
    nodes = {}
    for _ in range(count):
        name = r.read(64).split(b'\0',1)[0].decode('ascii')
        factor = r.unpack('f')[0]
        size = r.u32()
        keys = r.read(size*68)
        if size < 2 or struct.unpack_from('<I',keys,len(keys)-68)[0] == 0:
            raise ValueError('invalid export-node key range')
        nodes[name] = (factor, size, keys)
    return duration, nodes


def blade_points(data):
    r=Reader(data)
    if r.read(4)!=b'POLY':raise ValueError('not POL')
    version,meshes=r.unpack('2I');r.read(meshes*52)
    result=[]
    if version<=100:return result
    for _ in range(r.u32()):
        name=r.read(32).split(b'\0',1)[0].decode('ascii')
        matrix=r.unpack('16f');r.u32();data=r.read(r.u32())
        # Original POL loader 10010570 transforms the origin by this matrix;
        # 100105f2 parses RGB and makes alpha 255. All shipped tags are blades.
        rgb=[int(x)for x in data.split()] if data else [255,255,255]
        if len(rgb)!=3 or any(x<0 or x>255 for x in rgb):raise ValueError('invalid blade RGB')
        result.append(dict(name=name,position=matrix[12:15],color=0xff000000|(rgb[0]<<16)|(rgb[1]<<8)|rgb[2]))
    return result


class OriginalExportNodeSampler:
    def __init__(self, runtime_image, gbengine):
        self.cpu = OriginalEffectCPU(runtime_image, gbengine)
        self.output = self.cpu.alloc(64)
    def create(self, node):
        factor, count, keys = node
        obj, pointer = self.cpu.alloc(80), self.cpu.alloc(len(keys))
        self.cpu.put_u32(obj+0x40,count)
        self.cpu.put_u32(obj+0x44,pointer)
        self.cpu.put_f32(obj+0x48,factor)
        self.cpu.write(pointer,keys)
        return obj
    def sample(self, obj, native_tick):
        self.cpu.call(0x1000ada0,obj,(self.output,int(native_tick)))
        matrix = struct.unpack('<16f',self.cpu.read(self.output,64))
        return tuple(matrix[k] for k in (0,1,2,4,5,6,8,9,10,12,13,14))


def weapon_items(data):
    text = data.decode('ascii',errors='ignore')
    result=[]
    for block in text.split('#End_Current'):
        fields={line.split(':',1)[0].strip(): line.split(':',1)[1].strip().split()[0]
                for line in block.splitlines() if ':' in line and line.split(':',1)[1].strip()}
        if 'Item_ID' in fields:
            result.append(dict(item_id=int(fields['Item_ID']),model=fields['Item_ModelID'].lower(),
                image=fields['Item_ImageID'],weapon_type=int(fields['Item_TypeVal'])))
    return sorted(result,key=lambda x:x['item_id'])


def build(install, output, research):
    import build_assets as b
    from pal3_convert import convert_pol_actor_geometry, rgb565_texture
    from PIL import Image
    archive=b.CpkArchive(install/'basedata/basedata.cpk',b.LzoDecoder(b.locate_lzo(None)))
    entries=[];records=[];mapping=bytearray();points=bytearray()
    for index,item in enumerate(weapon_items(archive.read('cbdata/weapon.attrib'))):
        model=item['model']; image=item['image']; actor_id=60000+index
        path=f'weapon/{model}/{model}.pol'; texture=f'weapon/{model}/{model}{image}.dds'
        # The original archive misspells the WCC2 member with a space before .dds.
        # Resolve this sole exact spelling variant; retain it in provenance.
        if texture not in archive.entries and texture == 'weapon/wcc/wcc2.dds':
            texture = 'weapon/wcc/wcc2 .dds'
        data=archive.read(path); texture_data=archive.read(texture)
        frames,triangles,names=convert_pol_actor_geometry(read_pol(data),normalize_ground=False)
        if len(names)!=1: raise ValueError(f'weapon needs multiple material adapters: {path}')
        digest=hashlib.sha256(data+texture_data).digest()
        pixels=rgb565_texture(Image.open(io.BytesIO(texture_data)),256,256)
        packed=b.encode_actor_pack(frames,triangles,[pixels],digest,1)
        resource=f'role/{actor_id}_W.p3a'
        b.write_atomic(output/resource,b.encode_storage_blob(packed))
        entries.append(b.ManifestInput(b.ENTRY_ACTOR,resource,packed,actor_id=actor_id,
            action='W',actor_vertex_count=len(frames[0])))
        mapping+=WEAPON.pack(item['item_id'],actor_id,item['weapon_type'],0)
        nodes=blade_points(data)
        for node_index,node in enumerate(nodes):
            points+=BLADE_POINT.pack(actor_id,node_index,len(nodes),node['color'],*(round(x*65536)for x in node['position']))
        records.append(dict(**item,actor_id=actor_id,source=path,texture=texture,blade_points=nodes,
            vertices=len(frames[0]),triangles=len(triangles),sha256=digest.hex()))
    latest=(output/'manifest.p3m').read_bytes()
    # These synthetic IDs are reserved for exact equipment appearances.
    latest=b.upsert_manifest_entries(latest,entries)
    b.write_atomic(output/'manifest.p3m',latest)
    clips=json.loads((research.parent/'combo-actor-clips.json').read_text(encoding='utf8'))['clips']
    sampler=OriginalExportNodeSampler(research/'pal3-full-runtime.bin',install/'gbengine.dll')
    poses=json.loads((research/'combo-actor-formation-samples.json').read_text(encoding='utf8'))
    from pal3_combo_actor import ACTOR_IDS
    used_times={}
    for variants in poses.values():
        for frame in variants[0]:
            for actor,pose in zip(ACTOR_IDS,frame):
                used_times.setdefault((actor,pose['action']),set()).add(round(pose['clip_seconds']*4800))
    bones=bytearray();node_records=[];frame_times=bytearray()
    for clip in sorted(clips,key=lambda x:(x['actor_id'],int(x['action'][1:]))):
        data=archive.read(clip['source']);duration,nodes=export_nodes(data)
        times=vertex_frame_times(data)
        if len(times)!=clip['frames']:raise ValueError('original vertex frame count differs')
        if times[-1]!=duration-1:raise ValueError('original key period differs from clip header')
        for frame,tick in enumerate(times):
            frame_times+=FRAME_TIME.pack(clip['actor_id'],int(clip['action'][1:]),frame,tick)
        for hand,name in enumerate(('tag_weapon1','tag_weapon2')):
            if name not in nodes:continue
            obj=sampler.create(nodes[name]); times=sorted(used_times[clip['actor_id'],int(clip['action'][1:])])
            for native_tick in times:
                if not 0<=native_tick<duration or native_tick>65535:raise ValueError('invalid native clip clock')
                matrix=sampler.sample(obj,native_tick)
                bones+=BONE.pack(clip['actor_id'],int(clip['action'][1:]),native_tick,hand,0,
                    *(round(x*65536)for x in matrix))
            node_records.append(dict(actor_id=clip['actor_id'],action=clip['action'],
                hand=hand,samples=len(times),duration=duration,source_sha256=hashlib.sha256(data).hexdigest()))
    (research/'combo-weapon-section.bin').write_bytes(mapping)
    (research/'combo-blade-point-section.bin').write_bytes(points)
    (research/'combo-bone-section.bin').write_bytes(bones)
    (research/'combo-frame-time-section.bin').write_bytes(frame_times)
    (research/'combo-weapons.json').write_text(json.dumps(dict(weapons=records,nodes=node_records),indent=2),encoding='utf8')
    print(f'Converted {len(records)} equipment appearances; {len(bones)//BONE.size} original bone matrices; max vertices {max(x["vertices"]for x in records)}')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--install',type=Path,default=Path('D:/Program Files (x86)/Steam/steamapps/common/PAL3'))
    p.add_argument('--output',type=Path,default=Path('build/resources/PAL3'))
    p.add_argument('--research',type=Path,default=Path('build/reports/original-effect-research'))
    a=p.parse_args();build(a.install,a.output,a.research)

if __name__=='__main__':main()
