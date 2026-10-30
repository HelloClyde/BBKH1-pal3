"""PC-only boundary, wrap, alias and ABI checks of the compiled span leaf."""
from pathlib import Path
import argparse,hashlib,json,os,random,struct,sys
os.environ['PAL3_MXU_MODEL']='native'
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tests'))
from mips_smoke import Machine
from unicorn import UC_HOOK_MEM_WRITE
import unicorn.mips_const as reg

def packed(value,gap):return (value&0xffffff)|((value&0xff000000)<<gap)&0xffffffff
def signed(value):return (value&0x7fffffff)-(value&0x80000000)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bda',type=Path,required=True);parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();meta=json.loads(args.bda.with_suffix('.build.json').read_text())
    assert hashlib.sha256(args.bda.read_bytes()).hexdigest()==meta['sha256']
    m=Machine(args.bda,files={},path=None)
    color,depth,texture,descriptor=0x81101002,0x81102002,0x81110000,0x81109000
    stack=(meta['symbols']['__app_stack_top']-512)&~15;stop=0x83fffffc
    randomizer=random.Random(0x5350414e)
    tile=[randomizer.randrange(65536) for _ in range(128*128)]
    tile_bytes=struct.pack('<16384H',*tile);m.write(texture,tile_bytes)
    cases=[]
    for size in (64,128):
        for n in (0,1,2,3,4,5,7,8,15,16,17,31,32,33,63,64,65,127,128,255,256,479,480):
            for mask in range(16):cases.append((size,n,mask,100*65536+12345,13579,76543,100,237891,(-537511)&0xffffffff))
        for z in (0,1,65535,65536,0x7fffffff,0x80000000,0xffff0000,0xffffffff):
            for dz in (0,1,0xffff,0x10000,0x7fffffff,0x80000000,0xffff0000,0xffffffff):
                cases.append((size,480,15,z,0xffffffff,0x7fffffff,dz,0xffffffff,0x80000001))
        for _ in range(160):
            cases.append((size,randomizer.randrange(481),randomizer.randrange(16),*(randomizer.getrandbits(32) for _ in range(6))))
    expected_writes=[]
    def store(uc,access,address,length,value,unused):
        address&=0x1fffffff
        assert any(a<=address and address+length<=b for a,b in expected_writes),(hex(address),length)
    m.uc.hook_add(UC_HOOK_MEM_WRITE,store)
    checks=0
    for size,n,mask,z,u,v,dz,du,dv in cases:
        initial=[randomizer.randrange(65536) for _ in range(480)]
        depths=[65535 if mask&(1<<(i&3)) else (signed(z)>>16)&0xffff for i in range(480)]
        expected_color=initial[:];expected_depth=depths[:]
        rz,ru,rv=z,u,v
        for i in range(n):
            d=signed(rz)>>16
            if 0<=d<expected_depth[i]:
                x=(ru>>21)&(size-1);y=(rv>>21)&(size-1)
                at=(x&7)|((y&7)<<3)|((x&~7)<<3)|((y&~7)*size)
                expected_color[i]=tile[at];expected_depth[i]=d
            rz=(rz+dz)&0xffffffff;ru=(ru+du)&0xffffffff;rv=(rv+dv)&0xffffffff
        sentinel=b'\x5a\xa5';rawcolor=sentinel+struct.pack('<480H',*initial)+sentinel
        rawdepth=sentinel+struct.pack('<480H',*depths)+sentinel
        m.write(color-2,rawcolor);m.write(depth-2,rawdepth)
        vg=3 if size==64 else 4
        values=(color,depth,texture,n,z,packed(u,3)|0x7000000,packed(v,vg)|(((1<<vg)-1)<<24),
            dz,packed(du,3),packed(dv,vg),0x7000000,((1<<vg)-1)<<24,
            (7|(((size-1)&~7)<<3))<<1,(56|(((size-1)&~7)*size))<<1)
        encoded=struct.pack('<14I',*values);m.write(descriptor,encoded)
        preserved={getattr(reg,'UC_MIPS_REG_'+name):randomizer.getrandbits(32)
            for name in ('S0','S1','S2','S3','S4','S5','S6','S7','S8','GP','HI','LO')}
        preserved[reg.UC_MIPS_REG_SP]=stack;preserved[reg.UC_MIPS_REG_RA]=stop
        cp0=m.uc.reg_read(reg.UC_MIPS_REG_CP0_STATUS)
        for key,value in preserved.items():m.uc.reg_write(key,value)
        m.uc.reg_write(reg.UC_MIPS_REG_A0,descriptor)
        expected_writes[:]=[(color&0x1fffffff,(color&0x1fffffff)+n*2),
            (depth&0x1fffffff,(depth&0x1fffffff)+n*2),((stack-16)&0x1fffffff,stack&0x1fffffff)]
        m.uc.emu_start(meta['symbols']['pal3_scalar_tiled_span'],stop,count=100000)
        assert m.uc.reg_read(reg.UC_MIPS_REG_PC)==stop
        assert all(m.uc.reg_read(key)==value for key,value in preserved.items()),'Callee-saved ABI'
        assert m.uc.reg_read(reg.UC_MIPS_REG_CP0_STATUS)==cp0
        assert m.read(color-2,964)==sentinel+struct.pack('<480H',*expected_color)+sentinel,(size,n,mask,z,dz)
        assert m.read(depth-2,964)==sentinel+struct.pack('<480H',*expected_depth)+sentinel,(size,n,mask,z,dz)
        assert m.read(descriptor,56)==encoded
        assert m.read(texture,len(tile_bytes))==tile_bytes
        checks+=1
    report=dict(ok=True,sha256=meta['sha256'],cases=checks,hardware_verified=False,
        scope='Compiled ordinary BDA scalar leaf; original-coordinate reference, 2-byte alignment, canaries, exact write ranges, callee GPR/HI/LO/CP0 preservation')
    args.output.parent.mkdir(parents=True,exist_ok=True);args.output.write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))

if __name__=='__main__':main()
