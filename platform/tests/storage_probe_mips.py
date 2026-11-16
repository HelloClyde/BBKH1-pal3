"""Execute the complete game's storage hook; timing here is not hardware time."""
import argparse,json,struct,sys,time
from pathlib import Path
from gameplay_mips import Pal3Machine
from clock_game_mips import ClockRegisterModel
from unicorn.mips_const import UC_MIPS_REG_PC,UC_MIPS_REG_V0

class StorageMachine(ClockRegisterModel,Pal3Machine):
    def fopen(self,path,mode,*rest):
        name=self.string(path);access=self.string(mode)
        if '\\benchexact\\' in name.lower():
            p=self.bench/name.rsplit('\\',1)[1]
            assert access=='rb'
            h=self.next_handle;self.next_handle+=1;self.handles[h]=(name.lower(),access,p.open('rb'));return h
        return super().fopen(path,mode,*rest)

def main():
    p=argparse.ArgumentParser();p.add_argument('--bda',type=Path,required=True);p.add_argument('--resources',type=Path,required=True)
    p.add_argument('--bench',type=Path,required=True);p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args()
    a.output_dir.mkdir(parents=True,exist_ok=True)
    m=StorageMachine(a.bda,a.resources,a.output_dir,'title',25);m.bench=a.bench
    # Preserve the benchmark's fixed clock explicitly now that default is off.
    from clock_settings_mips import config_file,config_path
    m.files[config_path()]=config_file(2)
    while not m.finished and time.monotonic()-m.started<180:
        m.uc.emu_start(m.uc.reg_read(UC_MIPS_REG_PC) or 0x83c00020,0,timeout=20_000_000,count=100_000_000)
    probe=list(struct.unpack('<148I',m.read(m.meta['symbols']['pal3_storage_probe'],592)))
    rows=[probe[4+i*8:12+i*8] for i in range(probe[2])]
    assert m.finished and m.uc.reg_read(UC_MIPS_REG_V0)==0
    assert probe[:4]==[0x53545a31,2,18,0],probe[:4]
    assert all(row[3]==0 for row in rows) and not m.allocations and not m.handles
    clock=list(struct.unpack('<52I',m.read(m.meta['symbols']['h1_clock_stats'],208)))
    assert clock[2:4]==[2,0] and clock[8:19]==clock[41:52]
    result=dict(ok=True,bda_sha256=m.meta['sha256'],probe=probe,hardware_timing=False,all_decoded_crc_equal=True,
                restored_clock=True,normal_game_title_and_exit=True,seconds=time.monotonic()-m.started)
    (a.output_dir/'verification.json').write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in result.items() if k!='probe'}),flush=True)

if __name__=='__main__':main()
