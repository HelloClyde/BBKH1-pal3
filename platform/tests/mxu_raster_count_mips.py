"""Count actual guest instructions including the complete MXU state guard."""
from pathlib import Path
import json,os,struct,sys,time
os.environ['PAL3_MXU_MODEL']='native'
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tests'))
from mips_smoke import Machine
from pal3_mxu_native_model import InstructionCounter
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_RA,UC_MIPS_REG_PC
bda=Path(sys.argv[1]);meta=json.loads(bda.with_suffix('.build.json').read_text());m=Machine(bda,files={},path=None)
payload=bda.read_bytes()[30812:];records=[];active={}

class CPUInstructionCounter:
    """Plain-MIPS probes may link no MXU section at all."""
    def __init__(self,machine,payload):
        self.machine=machine;self.count=0
        self.hook=machine.uc.hook_add(UC_HOOK_CODE,self.tick,begin=0x83c00020,end=0x83ffffff)
    def tick(self,*args):self.count+=1
    def stop(self):
        self.machine.uc.hook_del(self.hook);return self.count
def entered(uc,address,size,unused):
    assert not active
    case=struct.unpack('<4I',m.read(meta['symbols']['pal3_count_case'],16))
    counter=InstructionCounter if m.mxu is not None else CPUInstructionCounter
    active.update(counter=counter(m,payload),case=case,ra=uc.reg_read(UC_MIPS_REG_RA))
    def returned(uc,address,size,unused):
        count=active['counter'].stop();records.append(dict(mode=active['case'][0],size=active['case'][1],count=active['case'][2],mask=active['case'][3],instructions=count))
        uc.hook_del(active['hook']);active.clear()
    active['hook']=uc.hook_add(UC_HOOK_CODE,returned,begin=active['ra'],end=active['ra'])
for name in ['pal3_count_cpu','pal3_count_mxu']:
    at=meta['symbols'][name];m.uc.hook_add(UC_HOOK_CODE,entered,begin=at,end=at)
started=time.monotonic()
while not m.finished and time.monotonic()-started<120:
    m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=5000000,count=0)
result=struct.unpack('<I',m.read(meta['symbols']['pal3_accel_probe_result'],4))[0]
r=dict(ok=m.finished and result==0x600d and len(records)==384,result=result,records=records,
       sha256=meta['sha256'],hardware_verified=False,kind='Guest instruction counts, not cycles or FPS')
(bda.parent/'instruction-counts.json').write_text(json.dumps(r,indent=2)+'\n')
for n in [16,32,64,128,256,480]:
    row={}
    for mask in [0,5,15]:
        cpu=sum(v['instructions'] for v in records if v['count']==n and v['mask']==mask and v['mode']==0)
        mxu=sum(v['instructions'] for v in records if v['count']==n and v['mask']==mask and v['mode']==1)
        row[mask]=dict(cpu=cpu,mxu=mxu,ratio=round(mxu/cpu,3))
    print(n,row,flush=True)
assert r['ok'],r['result']
