import hashlib,os,shutil,struct,subprocess,sys,tempfile,unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/legacy_assets'))
from pal3_pack import build_pack,SectionPayload as P,SectionType as S
from pack_asset_bundle import build_asset_bundle

class ActorLodTest(unittest.TestCase):
    def test_atomic_switch_memory_failure_and_quality_selection(self):
        cc=shutil.which('gcc')
        if not cc:self.skipTest('host GCC required')
        with tempfile.TemporaryDirectory(dir=ROOT/'build') as tmp:
            root=Path(tmp);(root/'role').mkdir();(root/'lod1/role').mkdir(parents=True);(root/'lod2/role').mkdir(parents=True)
            frames=[(-10,0,0),(10,0,0),(0,80,0),(0,40,5)]*2
            def pack(nv,tex,lod=None):
                rows=frames if nv==4 else [frames[i] for i in (0,1,2,4,5,6)]
                tri=struct.pack('<HiiHiiHiiH',0,0,0,1,32*tex,0,2,0,32*tex,0)
                sections=[P(S.ACTOR_INFO,struct.pack('<6I',2,nv,1,tex,tex,1),1,24),
                    P(S.ACTOR_FRAMES,b''.join(struct.pack('<3h',*p) for p in rows),2*nv,6),
                    P(S.ACTOR_TRIANGLES,tri,1,32),P(S.ACTOR_TEXTURE,b'\xff\xff'*(tex*tex),1,tex*tex*2),
                    P(S.ACTOR_TIMING,struct.pack('<I',123),1,4)]
                if lod:sections.append(P(0x30006,lod,1,len(lod)))
                return build_pack(b'P3A\0',sections,b'\0'*32,flags=1)
            full=pack(4,128);meta=struct.pack('<10I6i32s',1,1,len(full),4,2,1,128,128,1,65536,-10,0,0,10,80,5,hashlib.sha256(full).digest())
            (root/'metadata.bin').write_bytes(meta)
            (root/'role/102_C01.p3a').write_bytes(full)
            (root/'lod1/role/102_C01.p3a').write_bytes(pack(3,64,meta))
            meta2=bytearray(meta);struct.pack_into('<I',meta2,4,2)
            (root/'lod2/role/102_C01.p3a').write_bytes(pack(3,32,bytes(meta2)))
            # Sidecar includes only the LOD namespace, as a real installation does.
            # Rebuild with the lod1 prefix in the hashed directory.
            (root/'role/102_C01.p3a').rename(root/'full.p3a.tmp')
            bundle,_=build_asset_bundle(root)
            (root/'full.p3a.tmp').rename(root/'role/102_C01.p3a')
            (root/'PAL3LOD.PAK').write_bytes(bundle)
            exe=root/'test.exe';env=os.environ.copy()
            cmd=[cc,'-O2','-flto','-ffunction-sections','-fdata-sections','-Wl,--gc-sections',
                 '-DH1PAL3_NATIVE=1','-DPAL3_ACTOR_LOD=1','-DPAL3_ACTOR_CLIP_BOUNDS_CULL=1','-Iinclude','-Iplatform','-Isdk/sdk/include',
                 'tests/actor_lod_test.c','tests/actor_lod_renderer_test.c','-o',str(exe)]
            p=subprocess.run(cmd,cwd=ROOT,env=env,capture_output=True,text=True);self.assertEqual(p.returncode,0,p.stdout+p.stderr)
            p=subprocess.run([str(exe),str(root)],cwd=ROOT,env=env,capture_output=True,text=True)
            self.assertEqual(p.returncode,0,p.stdout+p.stderr);print(p.stdout.strip())

if __name__=='__main__':unittest.main()
