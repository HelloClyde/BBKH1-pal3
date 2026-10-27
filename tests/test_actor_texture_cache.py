"""Verify real H1 actor texture sharing, compaction and ownership failures."""
from pathlib import Path
import shutil, subprocess, sys, tempfile, unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pack_role import encode_actor_pack

class ActorTextureCacheTests(unittest.TestCase):
    def test_shared_atlas_lifecycle(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(prefix='pal3-shared-texture-') as tmp:
            folder=Path(tmp);exe=folder/'test.exe';paths=[]
            for index in range(3):
                texture=[0xffff]*(256*256)
                if index==2:texture[1024]=0x07e0
                data=encode_actor_pack([[(7 if index==1 else 0,0,0),(1,0,0),(0,0,1)]],
                    [[(0,0,0),(1,8192,0),(2,0,8192)]],texture,bytes(32),1234)
                path=folder/f'{index}.p3a';path.write_bytes(data);paths.append(str(path))
            result=subprocess.run([cc,'-std=gnu11','-O2','-flto','-ffunction-sections',
                '-fdata-sections','-DH1PAL3_NATIVE=1','-Wall','-Wextra','-Werror',
                '-Wno-attributes','-Wno-pointer-to-int-cast','-I',str(ROOT/'platform'),
                '-I',str(ROOT/'include'),str(ROOT/'tests/actor_texture_cache_test.c'),
                '-Wl,--gc-sections','-o',str(exe)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            result=subprocess.run([str(exe),*paths],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)

if __name__=='__main__':unittest.main()
