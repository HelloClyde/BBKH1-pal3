from pathlib import Path
import shutil,struct,subprocess,sys,tempfile,unittest,zlib
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pal3_pack import build_pack,SectionPayload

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
            exe=out/'test.exe'
            cmd=[compiler,'-std=gnu11','-O2','-DH1PAL3_NATIVE=1','-Wall','-Wextra','-Werror','-Wno-attributes',
                '-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),
                str(ROOT/'tests/skill_visual_test.c'),str(ROOT/'src/skill_visual.c'),str(ROOT/'src/performance.c'),'-o',str(exe)]
            r=subprocess.run(cmd,capture_output=True,text=True);self.assertEqual(r.returncode,0,r.stdout+r.stderr)
            r=subprocess.run([str(exe),str(out)],capture_output=True,text=True);self.assertEqual(r.returncode,0,r.stdout+r.stderr)
            self.assertIn('CRC, bounds, OOM and cleanup passed',r.stdout);print(r.stdout.strip())

if __name__=='__main__':unittest.main()
