"""Read-only opaque-map fragment counts in the complete ordinary MIPS game.

Observe the actual unsigned depth-comparison instructions. No guest code,
register, input state or game memory is replaced. This is not hardware timing.
"""
from pathlib import Path
import argparse,hashlib,json,struct,time
from elftools.elf.elffile import ELFFile
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_0,UC_MIPS_REG_PC,UC_MIPS_REG_V0
from lossless_scene_mips import ExactScene,s


class DepthProfile(ExactScene):
    def __init__(self,*args):
        self.profile_hooks=[];self.profile_frame=None;self.profile_seen=-1
        self.attempts=self.passed=0;self.profile=[];self.sites=[]
        super().__init__(*args)

    def find_depth_sites(self,bda):
        with bda.with_suffix('.elf').open('rb') as stream:
            symbols=ELFFile(stream).get_section_by_name('.symtab')
            symbol=symbols.get_symbol_by_name('pal3_plane_half_tiled')[0]
            start,size=int(symbol['st_value']),int(symbol['st_size'])
        code=struct.unpack('<'+'I'*(size//4),self.read(start,size))
        for i,word in enumerate(code):
            if word>>26==0 and word&63==0x2b:  # SLTU, before it changes rd.
                left,right=(word>>21)&31,(word>>16)&31
                assert any(w>>26==0x25 and (w>>16)&31==right for w in code[max(0,i-16):i]),'Not a loaded halfword depth'
                self.sites.append(dict(address=start+i*4,word=word,left=left,right=right))
        assert len(self.sites)==7,'Re-audit a new compiler/function before profiling'

    def compare(self,uc,address,*args):
        site=self.site_by_address[address]
        left=uc.reg_read(UC_MIPS_REG_0+site['left'])&0xffffffff
        right=uc.reg_read(UC_MIPS_REG_0+site['right'])&0xffffffff
        self.attempts+=1;self.passed+=left<right

    def event(self,*args):
        frame=self.stats()[2]
        if frame!=self.profile_seen:
            if self.profile_hooks:
                for hook in self.profile_hooks:self.uc.hook_del(hook)
                self.profile_hooks=[]
                self.profile.append(dict(frame=frame,attempts=self.attempts,passed=self.passed,
                    rejected=self.attempts-self.passed,pass_ratio=self.passed/self.attempts if self.attempts else None))
            if frame+1 in (5,25,55):
                self.profile_frame=frame+1;self.attempts=self.passed=0
                self.site_by_address={site['address']:site for site in self.sites}
                self.profile_hooks=[self.uc.hook_add(UC_HOOK_CODE,self.compare,begin=site['address'],end=site['address']) for site in self.sites]
            self.profile_seen=frame
        return super().event(*args)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('bda','resources','fixture','baseline-report','output-dir'):
        parser.add_argument('--'+name,type=Path,required=True)
    a=parser.parse_args();a.output_dir.mkdir(parents=True,exist_ok=True)
    cached=json.loads(a.baseline_report.read_text())
    comparison=json.loads((a.baseline_report.parent.parent/'verification.json').read_text())
    assert cached['ok'] and comparison['ok'] and cached['sha256']==hashlib.sha256(a.bda.read_bytes()).hexdigest()
    assert comparison['fixture_sha256']==hashlib.sha256(a.fixture.read_bytes()).hexdigest()
    assert comparison['frames']==80 and comparison['quiet_frames']==12
    s.CASES['depth-profile']={};s.encode=lambda config:a.fixture.read_bytes()
    DepthProfile.quiet_frames=12
    machine=DepthProfile(a.bda,a.resources,a.output_dir,'depth-profile',80)
    machine.find_depth_sites(a.bda);error=None
    try:
        while not machine.finished and time.monotonic()-machine.started<900:
            machine.uc.emu_start(machine.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=10_000_000,count=100_000_000)
        assert machine.finished and machine.uc.reg_read(UC_MIPS_REG_V0)==0
        assert not machine.allocations and not machine.handles and not machine.audio_active and not machine.gui_active
        assert machine.hashes==cached['frames'],'Observation changed a rendered frame'
        assert [row['frame'] for row in machine.profile]==[5,25,55]
        # An early frame may skip this map shader entirely. Zero is a valid
        # observation; require two active samples to verify the observer.
        assert sum(row['attempts']>0 for row in machine.profile)>=2
        assert 'SCE_VM=ERROR' not in machine.log()
    except Exception as exception:error=repr(exception)
    report=dict(ok=error is None,error=error,sha256=machine.meta['sha256'],hardware_verified=False,
        kind='Observed opaque tiled map depth tests; not all map textures or hardware timing',
        frames=machine.profile,observed_instruction_sites=machine.sites,
        identical_color_depth_frames=len(machine.hashes) if machine.hashes==cached['frames'] else 0)
    (a.output_dir/'verification.json').write_text(json.dumps(report,indent=2)+'\n')
    (a.output_dir/'game.log').write_text(machine.log())
    print(json.dumps(report,indent=2),flush=True)
    if error:raise SystemExit(1)


if __name__=='__main__':main()
