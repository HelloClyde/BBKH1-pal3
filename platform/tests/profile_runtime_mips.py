"""Profile full-game MIPS work between real presents, with modeled services.

Instruction attribution is not physical H1 timing. Reuses exact AUTOTEST
fixtures and native input routes from perf_scene_mips.
"""
import argparse,ctypes as c,hashlib,json,runpy,sys
from pathlib import Path
from elftools.elf.elffile import ELFFile
from unicorn import UC_HOOK_BLOCK
from unicorn.unicorn_py3.unicorn import uclib
import scenarios_mips as scenarios

parser=argparse.ArgumentParser(add_help=False)
parser.add_argument('--profile-elf',required=True,type=Path)
args,remaining=parser.parse_known_args()
support=scenarios.ROOT/'build/perf15-profile-support'
source=support/'profile.c'
dll=support/(hashlib.sha256(source.read_bytes()).hexdigest()[:16]+'.dll')
assert dll.is_file(), 'Run profile_render_mips once to build the native profiler'
class Data(c.Structure):
    _fields_=[('map',c.POINTER(c.c_uint16)),('counts',c.POINTER(c.c_uint64)),
              ('starts',c.POINTER(c.c_uint32)),('calls',c.POINTER(c.c_uint64))]
Base=scenarios.ScenarioMachine
class RuntimeMachine(Base):
    def __init__(self,*pos,**kw):
        super().__init__(*pos,**kw)
        elf_metadata=json.loads(args.profile_elf.with_suffix('.build.json').read_text(encoding='utf-8'))
        assert elf_metadata['sha256']==self.meta['sha256'],'ELF does not match the executed BDA'
        self.names=['unknown'];starts=[0];self.lookup=(c.c_uint16*(0x400000//4))()
        with args.profile_elf.open('rb') as stream:
            symbols=ELFFile(stream).get_section_by_name('.symtab')
            for symbol in symbols.iter_symbols():
                address,size=symbol['st_value'],symbol['st_size']
                if symbol['st_info']['type']!='STT_FUNC' or not size or not 0x83c00000<=address<0x84000000:continue
                index=len(self.names);self.names.append(symbol.name);starts.append(address)
                for word in range((address-0x83c00000)//4,(address+size-0x83c00000)//4):self.lookup[word]=index
        self.counts=(c.c_uint64*len(self.names))();self.calls=(c.c_uint64*len(self.names))()
        self.starts=(c.c_uint32*len(starts))(*starts)
        self.data=Data(self.lookup,self.counts,self.starts,self.calls)
        self.library=c.CDLL(str(dll.resolve()));self.hook=c.c_size_t()
        assert uclib.uc_hook_add(self.uc._uch,c.byref(self.hook),UC_HOOK_BLOCK,
            c.cast(self.library.block,c.c_void_p),c.byref(self.data),c.c_uint64(0x83c00020),c.c_uint64(0x83ffffff))==0
        self.trace_frame=-1;self.previous_counts=None;self.previous_calls=None;self.frame_profiles=[]
    def event(self,code,key,*rest):
        frame=self.stats()[2]
        if frame!=self.trace_frame and frame>=3:
            counts=list(self.counts);calls=list(self.calls)
            if self.previous_counts is not None:
                values=sorted([(name,counts[i]-self.previous_counts[i],calls[i]-self.previous_calls[i])
                    for i,name in enumerate(self.names) if counts[i]!=self.previous_counts[i]],key=lambda p:p[1],reverse=True)
                self.frame_profiles.append(dict(frame=frame,functions=values))
            self.previous_counts=counts;self.previous_calls=calls;self.trace_frame=frame
            if frame>=self.limit:
                totals={}
                for row in self.frame_profiles:
                    for name,n,k in row['functions']:
                        entry=totals.setdefault(name,[0,0]);entry[0]+=n;entry[1]+=k
                summary=sorted([(name,*value) for name,value in totals.items()],key=lambda p:p[1],reverse=True)
                report=dict(bda_sha256=self.meta['sha256'],hardware_verified=False,
                    modeled_services=True,instruction_count_is_not_physical_timing=True,
                    frames=len(self.frame_profiles),summary=summary,frame_profiles=self.frame_profiles)
                (self.out/'runtime-instructions.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
                print(json.dumps(dict(profile_frames=len(self.frame_profiles),top_functions=summary[:20])),flush=True)
        return super().event(code,key,*rest)
scenarios.ScenarioMachine=RuntimeMachine
script=Path(__file__).with_name('perf_scene_mips.py')
sys.argv=[str(script),*remaining]
runpy.run_path(str(script),run_name='__main__')
