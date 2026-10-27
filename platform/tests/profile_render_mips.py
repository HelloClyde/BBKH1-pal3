"""Attribute executed MIPS blocks to functions; instruction counts, not H1 FPS."""
import ctypes as c
import hashlib
import os
from pathlib import Path
import subprocess
import json
from elftools.elf.elffile import ELFFile
from unicorn import UC_HOOK_BLOCK
from unicorn.unicorn_py3.unicorn import uclib
import render_quality_mips as quality

OUT=quality.ROOT/'build/perf15-profile-support'
OUT.mkdir(exist_ok=True)
source=OUT/'profile.c'
source.write_text('''#include <stdint.h>
typedef struct {uint16_t *map;uint64_t *counts;uint32_t *starts;uint64_t *calls;} profile;
__declspec(dllexport) void block(void *u,uint64_t a,uint32_t n,void *p){
 profile *s=p;(void)u;unsigned id=s->map[((uint32_t)a-0x83c00000u)>>2];
 s->counts[id]+=n/4;if((uint32_t)a==s->starts[id])++s->calls[id];
}''',encoding='utf-8')
dll=OUT/(hashlib.sha256(source.read_bytes()).hexdigest()[:16]+'.dll')
if not dll.exists():
    env=os.environ.copy();env['PATH']=r'C:\msys64\ucrt64\bin;'+env.get('PATH','')
    subprocess.run([r'C:\msys64\ucrt64\bin\gcc.exe','-O3','-shared',str(source),'-o',str(dll)],env=env,check=True)
class Data(c.Structure):
    _fields_=[('map',c.POINTER(c.c_uint16)),('counts',c.POINTER(c.c_uint64)),
              ('starts',c.POINTER(c.c_uint32)),('calls',c.POINTER(c.c_uint64))]
Original=quality.QualityMachine
class ProfileMachine(Original):
    def __init__(self,*args):
        super().__init__(*args)
        self.names=['unknown'];starts=[0];self.lookup=(c.c_uint16*(0x400000//4))()
        with (self.out/'H1PAL3.elf').open('rb') as stream:
            table=ELFFile(stream).get_section_by_name('.symtab')
            for symbol in table.iter_symbols():
                address,size=symbol['st_value'],symbol['st_size']
                if symbol['st_info']['type']!='STT_FUNC' or not size or not 0x83c00000<=address<0x84000000:continue
                index=len(self.names);self.names.append(symbol.name);starts.append(address)
                for word in range((address-0x83c00000)//4,(address+size-0x83c00000)//4):self.lookup[word]=index
        self.profile_counts=(c.c_uint64*len(self.names))();self.profile_calls=(c.c_uint64*len(self.names))()
        self.profile_starts=(c.c_uint32*len(starts))(*starts)
        self.data=Data(self.lookup,self.profile_counts,self.profile_starts,self.profile_calls)
        self.library=c.CDLL(str(dll.resolve()));self.profile_hook=c.c_size_t()
        assert uclib.uc_hook_add(self.uc._uch,c.byref(self.profile_hook),UC_HOOK_BLOCK,
            c.cast(self.library.block,c.c_void_p),c.byref(self.data),c.c_uint64(0x83c00020),c.c_uint64(0x83ffffff))==0
    def begin(self,uc,*args):
        super().begin(uc,*args)
        if self.phase==6:
            c.memset(self.profile_counts,0,c.sizeof(self.profile_counts))
            c.memset(self.profile_calls,0,c.sizeof(self.profile_calls))
    def end(self,*args):
        if self.phase==6:
            assert uclib.uc_hook_del(self.uc._uch,self.profile_hook)==0
            values=sorted(zip(self.names,list(self.profile_counts),list(self.profile_calls)),key=lambda p:p[1],reverse=True)
            (self.out/'function-instructions.json').write_text(json.dumps(values,indent=2),encoding='utf-8')
            print(json.dumps(values[:16]),flush=True)
        super().end(*args)
quality.QualityMachine=ProfileMachine
quality.main()
