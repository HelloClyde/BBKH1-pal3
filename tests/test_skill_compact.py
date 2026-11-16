from pathlib import Path
import hashlib,shutil,struct,subprocess,sys,tempfile,unittest,zlib
import lz4.block
ROOT=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(ROOT/'tools'),str(ROOT/'tools/legacy_assets')]
from pal3_pack import build_pack,SectionPayload

def crc(data):return zlib.crc32(data)&0xffffffff
def quad(n,texture=0):return struct.pack('<HHI12i4h',texture,0,0xff00ff00,*([n]*12),0,0,4096,4096)
def compress(data):return lz4.block.compress(data,store_size=False)

def fixture(group=200,mutation='',large=False):
    w=h=1024 if large else 16
    px=(bytes(range(256))*8192) if large else bytes([255])*(w*h*2)
    alpha=(bytes(range(256))*4096) if large else bytes([255])*(w*h)
    tag=hashlib.sha256(struct.pack('<2I',w,h)+px+alpha).digest()
    pp,pa=(px,alpha) if large else (compress(px),compress(alpha));codecs=0 if large else 3
    row=list((w,h,0,len(pp),len(px),crc(px),len(pp),len(pa),len(alpha),crc(alpha),codecs,0))
    if mutation=='pool_bounds':row[2]=0x7fffffff
    if mutation=='pool_crc':row[5]^=1
    row=struct.pack('<12I',*row);info=struct.pack('<4I32s',1,1,0,0,tag)
    pool_crc=crc(info+row)^(1 if mutation=='pool_meta' else 0)
    pool_data=bytearray(pp+pa)
    if mutation=='pool_data':pool_data[0]^=0x80
    pool=build_pack(b'P3I\0',[SectionPayload(0x90010,info,1,48),SectionPayload(0x90011,row,1,48),
        SectionPayload(0x90012,bytes(pool_data),len(pool_data),1),SectionPayload(0x90013,struct.pack('<I',pool_crc),1,4)],bytes(32))
    raw=b''.join(quad(i) for i in range(33));padded=raw+bytes(4096-len(raw))
    shuffled=b''.join(padded[at+lane:at+2048:64] for at in (0,2048) for lane in range(64))
    first=bytearray(compress(shuffled));second_raw=quad(7,1 if mutation=='frame_quad' else 0);second=compress(second_raw)
    if mutation=='frame_data':first[0]^=0x80
    frames=bytes(16)+struct.pack('<4I',0,len(first)|0x80000000,8193 if mutation=='frame_limit' else 33,crc(raw))
    frames+=struct.pack('<4I',len(first),len(second),1,crc(second_raw))+bytes(16)
    geom=bytes(first)+second;clip=struct.pack('<4I',7,group,0,4);tex=struct.pack('<6I',w,h,0,0,0,0)
    refs=struct.pack('<I',1 if mutation=='refs' else 0)
    if mutation=='tag':tag=bytes([1])+tag[1:]
    meta_crc=crc(clip+frames+tex+refs+tag)^(1 if mutation=='group_crc' else 0)
    blob=build_pack(b'P3I\0',[SectionPayload(0x20015,clip,1,16),SectionPayload(0x20020,frames,4,16),
        SectionPayload(0x20021,geom,len(geom),1),SectionPayload(0x20018,tex,1,24),
        SectionPayload(0x20023,refs,1,4),SectionPayload(0x20024,tag,1,32),SectionPayload(0x20022,struct.pack('<I',meta_crc),1,4)],bytes(32))
    return blob,pool

class CompactSkillTests(unittest.TestCase):
    def test_new_format_failure_cleanup_and_random_access(self):
        compiler=shutil.which('gcc')
        if not compiler:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-compact-') as tmp:
            root=Path(tmp)
            for variant in ('valid','group_crc','tag','refs','frame_limit','pool_meta','pool_data','pool_bounds','pool_crc','frame_data','frame_quad','large_raw'):
                folder=root/variant;folder.mkdir()
                blob,pool=fixture(mutation=variant,large=variant=='large_raw')
                (folder/'200.p3i').write_bytes(blob);(folder/'textures.p3i').write_bytes(pool)
            (root/'valid/201.p3i').write_bytes(fixture(201)[0])
            exe=root/'test.exe'
            cmd=[compiler,'-std=gnu11','-O2','-DH1PAL3_NATIVE=1','-Wall','-Wextra','-Werror','-Wno-attributes',
                '-ffunction-sections','-fdata-sections','-Wl,--gc-sections','-I',str(ROOT/'platform'),'-I',str(ROOT/'include'),
                str(ROOT/'tests/skill_compact_test.c'),str(ROOT/'src/skill_visual.c'),str(ROOT/'src/performance.c'),'-o',str(exe)]
            p=subprocess.run(cmd,capture_output=True,text=True);self.assertEqual(p.returncode,0,p.stdout+p.stderr)
            p=subprocess.run([str(exe),str(root)],capture_output=True,text=True);self.assertEqual(p.returncode,0,p.stdout+p.stderr)
            self.assertIn('shared pool, CRC, bounds, OOM and cleanup passed',p.stdout);print(p.stdout.strip())

if __name__=='__main__':unittest.main()
