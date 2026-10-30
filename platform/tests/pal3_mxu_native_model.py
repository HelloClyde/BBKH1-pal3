"""C implementation of the lane model, for long integration runs.

This interprets the same actual extension words as the Python model. It does
not replace any target function or infer its expected output. Compare both
models with accel_probe.c before using it for a new instruction set.
"""
import ctypes as c
import hashlib, os, struct, subprocess
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_0,UC_MIPS_REG_PC,UC_MIPS_REG_CP0_STATUS
from unicorn.unicorn_py3.unicorn import uclib

class State(c.Structure):
    _fields_=[(n,c.c_void_p) for n in ('read','write','get','set','stop')]+[
        ('xr',c.c_uint32*17),('saved',c.c_uint32*17),('saved_status',c.c_uint32),
        ('error',c.c_uint32),('opcode',c.c_uint32),('operations',c.c_uint64),('calls',c.c_uint64),
        ('reg_zero',c.c_int),('reg_pc',c.c_int),('reg_status',c.c_int),('allow_release2',c.c_uint32)]

class Result:
    def __getitem__(self,key):
        assert not self.state.error,('MXU model',self.state.error,hex(self.state.opcode))
        return getattr(self.state,key)

class InstructionCounter:
    class Data(c.Structure):
        _fields_=[('read',c.c_void_p),('mxu_begin',c.c_uint64),('mxu_end',c.c_uint64),('cpu',c.c_uint64)]
    def __init__(self,machine,payload):
        self.machine=machine;self.library=machine.mxu.library;self.data=self.Data()
        self.data.read=c.cast(uclib.uc_mem_read,c.c_void_p).value
        begin=payload.index(struct.pack('<I',0x50334d58))+4;end=payload.index(struct.pack('<I',0x50334d59),begin)
        self.data.mxu_begin=0x83c00020+begin;self.data.mxu_end=0x83c00020+end
        self.before=machine.mxu['operations'];self.hook=c.c_size_t()
        result=uclib.uc_hook_add(machine.uc._uch,c.byref(self.hook),UC_HOOK_CODE,
            c.cast(self.library.pal3_instruction_hook,c.c_void_p),c.byref(self.data),c.c_uint64(0x83c00020),c.c_uint64(0x83ffffff))
        assert result==0,result
    def stop(self):
        assert uclib.uc_hook_del(self.machine.uc._uch,self.hook)==0
        return self.data.cpu+self.machine.mxu['operations']-self.before

def install(machine,payload):
    isa=os.environ.get('PAL3_MXU_ISA','mxu1');assert isa in ('mxu1','release2'),isa
    source=Path(__file__).with_name('pal3_mxu_model.c')
    out=source.parents[2]/'build/mxu-model';out.mkdir(exist_ok=True)
    dll=out/(hashlib.sha256(source.read_bytes()).hexdigest()[:16]+'.dll')
    if not dll.exists():
        env=os.environ.copy();env['PATH']=r'C:\msys64\ucrt64\bin;'+env.get('PATH','')
        subprocess.run([r'C:\msys64\ucrt64\bin\gcc.exe','-O3','-shared',str(source),'-o',str(dll)],check=True,env=env)
    result=Result();result.library=c.CDLL(str(dll));s=result.state=State()
    for field,name in [('read','uc_mem_read'),('write','uc_mem_write'),('get','uc_reg_read'),('set','uc_reg_write'),('stop','uc_emu_stop')]:
        setattr(s,field,c.cast(getattr(uclib,name),c.c_void_p).value)
    for i in range(1,16):s.xr[i]=(i*0x1234abcd)&0xffffffff
    s.xr[16]=6;s.reg_zero=UC_MIPS_REG_0;s.reg_pc=UC_MIPS_REG_PC;s.reg_status=UC_MIPS_REG_CP0_STATUS
    s.allow_release2=int(isa=='release2')
    begin=payload.index(struct.pack('<I',0x50334d58))+4;end=payload.index(struct.pack('<I',0x50334d59),begin)
    result.hook=c.c_size_t()
    status=uclib.uc_hook_add(machine.uc._uch,c.byref(result.hook),UC_HOOK_CODE,
        c.cast(result.library.pal3_mxu_hook,c.c_void_p),c.byref(s),c.c_uint64(0x83c00020+begin),c.c_uint64(0x83c00020+end-1))
    assert status==0,status
    return result
