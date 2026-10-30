"""Read-only capture of actual prepared halves in the complete MIPS game.

These records permit quick offline occluder-choice analysis. No game state is
modified, and neither counts nor host analysis time prove physical H1 FPS.
"""
from pathlib import Path
import hashlib,json,struct
from unicorn import UC_HOOK_CODE
import map_store_profile_mips as profile

class CapturedMap(profile.MapStores):
    def __init__(self,*args):
        self.capture_dir=Path(args[2]);self.batches=[]
        super().__init__(*args)
        address=self.meta['symbols']['pal3_partial_flush']
        self.uc.hook_add(UC_HOOK_CODE,self.capture_halves,begin=address,end=address)
    def capture_halves(self,uc,*args):
        if self.sample_frame is None:return
        used=struct.unpack('<I',self.read(self.meta['symbols']['pal3_commute_used'],4))[0]
        assert 0<used<=8192
        data=self.read(self.meta['symbols']['pal3_commute_halves'],used*88)
        name=f'halves-{self.sample_frame}-{len(self.batches)}.bin';(self.capture_dir/name).write_bytes(data)
        opaque={self.meta['symbols'][key] for key in ('pal3_plane_half_tiled','pal3_plane_half_tiled_uv64','pal3_plane_half_tiled_uv128') if key in self.meta['symbols']}
        self.batches.append(dict(frame=self.sample_frame,file=name,count=used,sha256=hashlib.sha256(data).hexdigest()))
        manifest=dict(bda_sha256=self.meta['sha256'],record_format='<16i3I6H',record_bytes=88,
            opaque_functions=sorted(opaque),batches=self.batches,kind='read-only full-game model capture; not physical timing')
        (self.capture_dir/'halves.json').write_text(json.dumps(manifest,indent=2)+'\n')

if __name__=='__main__':
    profile.MapStores=CapturedMap
    profile.main()
