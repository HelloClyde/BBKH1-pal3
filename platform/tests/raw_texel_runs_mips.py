"""Read-only raw-sampler source-index reuse, not timing or hardware evidence."""
from collections import Counter
from pathlib import Path
import argparse,hashlib,json,struct,time
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_A2,UC_MIPS_REG_A3,UC_MIPS_REG_SP,UC_MIPS_REG_PC,UC_MIPS_REG_V0
from lcd565_game_mips import Lcd565Scene
from lossless_scene_mips import s
def signed(value):return (value&0x7fffffff)-(value&0x80000000)
class RunProfile(Lcd565Scene):
    row_bounds_oracle=False
    def __init__(self,*args):
        self.run_counts={frame:Counter() for frame in (25,45)}
        super().__init__(*args)
        assert 'PAL3_MAP_RAW_RATIO=0' in self.meta['defines'] and 'pal3_raw_runtime_mode' not in self.meta['symbols']
        for size in (64,128):
            address=self.meta['symbols']['pal3_plane_half_raw'+str(size)]
            self.uc.hook_add(UC_HOOK_CODE,self.half_entry,user_data=size,begin=address,end=address)
    def half_entry(self,uc,address,length,size):
        frame=self.stats()[2]+1
        if frame not in self.run_counts:return
        c=self.run_counts[frame];c['half_calls']+=1
        args=struct.unpack('<9I',self.read(uc.reg_read(UC_MIPS_REG_SP)+16,36))
        right,ls,rs,base_ptr,dx_ptr,dy_ptr,origin,texture,unused=args
        base=struct.unpack('<3I',self.read(base_ptr,12));dx=struct.unpack('<3I',self.read(dx_ptr,12));dy=struct.unpack('<3I',self.read(dy_ptr,12))
        depth=struct.unpack('<I',self.read(uc.reg_read(UC_MIPS_REG_A0)+4,4))[0]
        start=signed(uc.reg_read(UC_MIPS_REG_A1));end=signed(uc.reg_read(UC_MIPS_REG_A2));left=uc.reg_read(UC_MIPS_REG_A3)&0xffffffff
        if start<0:left=(left-ls*start)&0xffffffff;right=(right-rs*start)&0xffffffff;start=0
        rows=[(base[i]+dy[i]*(start-signed(origin)))&0xffffffff for i in range(3)]
        for y in range(start,min(end,272)):
            lo=max(0,signed(left)>>16);hi=min(480,signed(right)>>16);n=max(0,hi-lo)
            if n:
                c['spans']+=1;c['fragments']+=n
                if dx[0]==0:c['constant_z_gradient_fragments']+=n
                z,u,v=[(rows[i]+dx[i]*lo)&0xffffffff for i in range(3)]
                initial_z=struct.unpack('<'+str(n)+'H',self.read(depth+2*(y*480+lo),2*n))
                indices=[];visible=[];zs=[]
                for j in range(n):
                    indices.append(((u>>21)&(size-1))|((v>>(15 if size==64 else 14))&((size-1)*size)))
                    visible.append(((signed(z)>>16)&0xffffffff)<initial_z[j])
                    if self.row_bounds_oracle:zs.append((signed(z)>>16)&0xffffffff)
                    z=(z+dx[0])&0xffffffff;u=(u+dx[1])&0xffffffff;v=(v+dx[2])&0xffffffff
                c['visible_fragments']+=sum(visible)
                if all(index==indices[0] for index in indices):c['constant_index_span_fragments']+=n
                c['consecutive_index_reuses']+=sum(indices[j]==indices[j-1] for j in range(1,n))
                for j in range(n%4,n,4):
                    c['four_block_fragments']+=4
                    if all(index==indices[j] for index in indices[j:j+4]):
                        c['constant_four_block_fragments']+=4
                        if all(visible[j:j+4]):c['constant_four_all_visible_fragments']+=4
                for j in range(n%2,n,2):
                    if indices[j]==indices[j+1] and visible[j] and visible[j+1]:c['constant_two_all_visible_fragments']+=2
                if self.row_bounds_oracle:
                    # Counterfactual exact current-depth max. A cheap maintained
                    # bound can only reject fewer blocks; this is an upper limit.
                    for j in range((-lo)&7,n-7,8):
                        c['aligned_eight_block_fragments']+=8
                        if not any(visible[j:j+8]):c['aligned_eight_all_rejected_fragments']+=8
                        if min(zs[j:j+8])>=max(initial_z[j:j+8]):c['oracle_eight_rejected_fragments']+=8
            rows=[(rows[i]+dy[i])&0xffffffff for i in range(3)]
            left=(left+ls)&0xffffffff;right=(right+rs)&0xffffffff
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('bda','resources','fixture','reference','output-dir'):p.add_argument('--'+key,type=Path,required=True)
    p.add_argument('--row-bounds-oracle',action='store_true')
    a=p.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
    reference=json.loads(a.reference.read_text());comparison=json.loads((a.reference.parent.parent/'verification.json').read_text())
    assert reference['ok'] and comparison['ok'] and reference['sha256']==hashlib.sha256(a.bda.read_bytes()).hexdigest()
    assert comparison['fixture_sha256']==hashlib.sha256(a.fixture.read_bytes()).hexdigest()
    RunProfile.quiet_frames=comparison['quiet_frames'];s.CASES['raw-runs']={};s.encode=lambda cfg:a.fixture.read_bytes()
    RunProfile.row_bounds_oracle=a.row_bounds_oracle
    m=RunProfile(a.bda,a.resources,a.output_dir,'raw-runs',len(reference['frames']));error=None
    try:
        while not m.finished and time.monotonic()-m.started<480:m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
        assert m.finished and m.uc.reg_read(UC_MIPS_REG_V0)==0
        assert m.hashes==reference['frames'] and not m.allocations and not m.handles and not m.audio_active and not m.gui_active
        m.verify_display_restored()
        assert any(c['fragments']>0 for c in m.run_counts.values())
    except Exception as e:error=repr(e)
    report=dict(ok=error is None,error=error,hardware_verified=False,kind='Read-only complete-game raw source-index/depth reuse; attempted and visible fragments, not cycles/FPS',row_bounds_oracle=a.row_bounds_oracle,sha256=reference['sha256'],identical_frames=len(m.hashes) if m.hashes==reference['frames'] else 0,samples={frame:dict(counts) for frame,counts in m.run_counts.items()})
    (a.output_dir/'verification.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report),flush=True)
    if error:raise SystemExit(1)
if __name__=='__main__':main()
