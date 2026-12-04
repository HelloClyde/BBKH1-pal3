from pathlib import Path
import shutil,struct,subprocess,sys,tempfile,unittest,zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pal3_pack import build_pack,parse_pack,SectionPayload

def control_fixture(mutation='',group=110):
    pack=parse_pack(fixture(group))
    sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags)for s in pack.sections]
    info=struct.pack('<8I',1,group,2,1 if mutation!='mask' else 0x800,72,0,0,0)
    actors=b''.join(struct.pack('<3i2hHBBIHHI',tick*65536,0,formation*65536,32767,0,211,255,7,
        273,0,1,65537 if mutation=='fraction' else 0)for tick in range(2)for formation in range(6))
    cameras=b''.join(struct.pack('<3i9hH',variant*65536,tick*65536,0,*([0]*9),
        3 if mutation=='camera' else tick)for tick in range(2)for variant in range(72))
    native=struct.pack('<8H',101,211,0,0,101,211,1,0 if mutation=='keys' else 80)
    matrix=(65536,0,0,0,65536,0,0,0,65536,5*65536,0,0)
    bones=struct.pack('<24i',*(matrix*2))*(11 if mutation=='bones' else 12)
    crc=zlib.crc32(info+actors+cameras+native+bones)^(1 if mutation in ('crc','bone_crc') else 0)
    sections.extend((SectionPayload(0x20040,info,1,32),SectionPayload(0x20041,actors,12,32),
        SectionPayload(0x20042,cameras,144,32),SectionPayload(0x20044,native,2,8),SectionPayload(0x20045,bones,len(bones)//96,96),
        SectionPayload(0x20043,struct.pack('<I',crc),1,4)))
    return build_pack(b'P3I\0',sections,bytes(32))

def movie_fixture(mutation='',group=120):
    clip=struct.pack('<4I',8,group,0,30);info=struct.pack('<16sI',b'../evil' if mutation=='name' else b't102',2)
    crc=zlib.crc32(clip+info)^(1 if mutation=='crc' else 0)
    return build_pack(b'P3I\0',[SectionPayload(0x20015,clip,1,16),SectionPayload(0x20030,info,1,20),
        SectionPayload(0x20022,struct.pack('<I',crc),1,4)],bytes(32))

def fixture(group,*,large=False,mutation=None):
    quad=struct.pack('<HHI12i4h',0,0,0xff00ff00,*([0]*12),0,0,4096,4096)
    if mutation=='texture':quad=struct.pack('<H',1)+quad[2:]
    packed=b'\xf0\x31'+quad
    frames=bytes(16)+struct.pack('<4I',8*1024*1024 if large else 0,len(packed),1,zlib.crc32(quad))+bytes(16)
    if mutation=='quad_crc':frames=frames[:28]+bytes(4)+frames[32:]
    if mutation=='frame_count':frames=frames[:24]+struct.pack('<I',8193)+frames[28:]
    clip=struct.pack('<4I',6,group,0,3)
    tex=struct.pack('<6I',2,2,0,0,0,0);pixels=b'\xff'*8;alpha=b'\xff'*4
    crc=0
    for part in (clip,frames,tex,pixels,alpha):crc=zlib.crc32(part,crc)
    sections=[SectionPayload(0x20015,clip,1,16),SectionPayload(0x20020,frames,3,16),
        SectionPayload(0x20021,bytes(8*1024*1024 if large else 0)+packed,8*1024*1024+len(packed) if large else len(packed),1),
        SectionPayload(0x20018,tex,1,24),SectionPayload(0x20019,pixels,4,2),SectionPayload(0x2001a,alpha,4,1),
        SectionPayload(0x20022,struct.pack('<I',crc^(1 if mutation=='meta_crc' else 0)),1,4)]
    blob=bytearray(build_pack(b'P3I\0',sections,bytes(32)))
    if mutation=='overlap':struct.pack_into('<I',blob,64+24+8,struct.unpack_from('<I',blob,72)[0])
    if mutation=='duplicate':struct.pack_into('<I',blob,64+24,0x20015)
    if mutation=='count':struct.pack_into('<I',blob,64+3*24+16,257)
    if mutation=='truncated':blob=blob[:-1]
    return blob

class SkillVisualTests(unittest.TestCase):
    def test_streaming_integrity_and_failure_cleanup(self):
        compiler=shutil.which('gcc')
        if not compiler:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-skill-') as tmp:
            out=Path(tmp)
            cases={100:None,101:None,102:'meta_crc',103:'overlap',104:'duplicate',105:'count',106:'truncated',107:'frame_count',108:'quad_crc',109:'texture'}
            for group,mutation in cases.items():(out/f'{group}.p3i').write_bytes(fixture(group,large=group==101,mutation=mutation))
            for group,mutation in enumerate(('', 'mask','fraction','camera','keys','crc','bones','bone_crc'),110):
                (out/f'{group}.p3i').write_bytes(control_fixture(mutation,group))
            for group,mutation in enumerate(('', 'name','crc'),120):(out/f'{group}.p3i').write_bytes(movie_fixture(mutation,group))
            (out/'battle').mkdir()
            for group,mutation in ((130,''),(131,'crc')):
                (out/f'{group}.p3i').write_bytes(fixture(group))
                pack=parse_pack(control_fixture(mutation,group))
                sections=[SectionPayload(s.type,bytes(s.data),s.count,s.stride,s.flags)for s in pack.sections if 0x20040<=s.type<=0x20045]
                (out/f'battle/{group}.p3i').write_bytes(build_pack(b'P3I\0',sections,bytes(32)))
            exe=out/'test.exe'
            cmd=[compiler,'-std=gnu11','-O2','-DH1PAL3_NATIVE=1','-Wall','-Wextra','-Werror','-Wno-attributes',
                '-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),
                str(ROOT/'tests/skill_visual_test.c'),str(ROOT/'src/skill_visual.c'),str(ROOT/'src/performance.c'),'-o',str(exe)]
            r=subprocess.run(cmd,capture_output=True,text=True);self.assertEqual(r.returncode,0,r.stdout+r.stderr)
            r=subprocess.run([str(exe),str(out)],capture_output=True,text=True,timeout=60);self.assertEqual(r.returncode,0,r.stdout+r.stderr)
            self.assertIn('CRC, bounds, OOM and cleanup passed',r.stdout);print(r.stdout.strip())

if __name__=='__main__':unittest.main()
