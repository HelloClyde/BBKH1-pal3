"""Independent JZ4740 MXU1 lane semantics; no modelled timing claims.

Only the delimited leaf kernels are intercepted. Ordinary MIPS, CP0 masking,
branches and stack accesses execute in Unicorn. Unknown extensions fail.
"""
import struct, os
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_0, UC_MIPS_REG_PC, UC_MIPS_REG_CP0_STATUS


def signed(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


def install(machine, payload):
    isa=os.environ.get('PAL3_MXU_ISA','mxu1')
    assert isa in ('mxu1','release2'),isa
    if os.environ.get('PAL3_MXU_MODEL')=='native':
        import sys
        sys.path.insert(0,str(__import__('pathlib').Path(__file__).parent))
        from pal3_mxu_native_model import install as native_install
        return native_install(machine,payload)
    begin=payload.index(struct.pack('<I',0x50334d58))+4
    end=payload.index(struct.pack('<I',0x50334d59),begin)
    state={'xr':[0]+[(i*0x1234abcd)&0xffffffff for i in range(1,16)]+[6],
           'operations':0,'calls':0}
    uc=machine.uc
    def hook(uc, address, size, unused):
        w=struct.unpack('<I',machine.read(address,4))[0]
        if w==0x27bdffb0:
            state['saved']=(state['xr'][:],uc.reg_read(UC_MIPS_REG_CP0_STATUS))
            state['calls']+=1
        if w==0x03e00008:
            assert (state['xr'],uc.reg_read(UC_MIPS_REG_CP0_STATUS))==state['saved'], 'MXU/IRQ state leaked'
        if w>>26!=28:return
        op=w&63;xr=state['xr'];a=(w>>6)&15;b=(w>>10)&15;c=(w>>14)&15;d=(w>>18)&15
        if op==0x06 or (op==0x27 and ((w>>18)&7)>=2) or (op==0x19 and (w>>22)&3):
            assert isa=='release2', 'JZ4740 MXU Release-1 rejects Release-2 instruction '+hex(w)
        state['operations']+=1
        assert not (uc.reg_read(UC_MIPS_REG_CP0_STATUS)&1),'MXU operation exposed to interrupts'
        if op in (0x2e,0x2f):
            n=(w>>6)&31;r=(w>>16)&31;assert n<=16
            if op==0x2e:uc.reg_write(UC_MIPS_REG_0+r,xr[n])
            elif n:xr[n]=uc.reg_read(UC_MIPS_REG_0+r)&0xffffffff
        else:
            assert xr[16]&1
            if op in (0x10,0x11):
                off=signed((w>>10)&1023,10)*4
                addr=(uc.reg_read(UC_MIPS_REG_0+((w>>21)&31))+off)&0xffffffff
                if op==0x10:xr[a]=struct.unpack('<I',machine.read(addr,4))[0]
                else:machine.word(addr,xr[a])
            elif op==0x32:
                sh=(w>>22)&15;vb,vc=xr[b],xr[c]
                xr[a]=((signed(vb,32)>>sh)&65535)<<16|((signed(vc,32)>>sh)&65535)
            elif op==0x1c:
                assert (w>>22)&15==0
                vb,vc=xr[b],xr[c]
                xr[a]=(((vb>>16)&255)+((vc>>16)&255))|((((vb>>24)&255)+((vc>>24)&255))<<16)
                xr[d]=((vb&255)+(vc&255))|((((vb>>8)&255)+((vc>>8)&255))<<16)
            elif op==0x0e:
                assert (w>>22)&15==0
                vb,vc=xr[b],xr[c]
                result=((vb+vc)&65535)|(((((vb>>16)+(vc>>16))&65535))<<16)
                xr[a]=result;xr[d]=result
            elif op==0x07:
                assert (w>>18)&63==6
                vb,vc=xr[b],xr[c]
                values=[signed(vc&65535,16),signed(vc>>16,16),signed(vb&65535,16),signed(vb>>16,16)]
                xr[a]=sum(max(0,min(255,v))<<(i*8) for i,v in enumerate(values))
            elif op==0x33:
                sh=(w>>22)&15;vb,vc=xr[b],xr[c]
                xr[a]=(signed(vb,32)>>sh)&0xffffffff
                xr[d]=(signed(vc,32)>>sh)&0xffffffff
            elif op==0x18:
                assert (w>>22)&3==0
                pattern=(w>>24)&3;vb,vc=xr[b],xr[c]
                for dest,flag,bit in ((a,2,31),(d,1,30)):
                    if not dest:continue
                    val=(vb-vc if pattern&flag else vb+vc)&0xffffffff
                    carry=int(vb>vc if pattern&flag else vb>val)
                    xr[16]=(xr[16]&~(1<<bit))|(carry<<bit);xr[dest]=val
            elif op in (0x34,0x35):
                sh=(w>>22)&15;vb,vc=xr[b],xr[c]
                def calc(v):
                    if op==0x34:return (((v&65535)<<sh)&65535)|((((v>>16)<<sh)&65535)<<16)
                    return ((v&65535)>>sh)|((v>>16>>sh)<<16)
                xr[a]=calc(vb);xr[d]=calc(vc)
            elif op==0x36:
                sh=(w>>22)&15;vb,vc=xr[b],xr[c]
                def arithmetic_half(v):
                    return ((signed(v&65535,16)>>sh)&65535)|(((signed(v>>16,16)>>sh)&65535)<<16)
                xr[a]=arithmetic_half(vb);xr[d]=arithmetic_half(vc)
            elif op==0x06:
                assert (w>>18)&7==1 and not ((w>>21)&31)
                vb,vc=xr[b],xr[c]
                xr[a]=int(signed(vb&65535,16)<signed(vc&65535,16))|(
                    int(signed(vb>>16,16)<signed(vc>>16,16))<<16)
            elif op==0x27:
                assert not ((w>>21)&31) and (w>>18)&7 in (6,7)
                vb,vc=xr[b],xr[c]
                xr[a]=(vb|vc) if (w>>18)&7==6 else (vb^vc)
            elif op==0x19:
                sub=(w>>22)&3;assert sub in (0,2)
                vb,vc=xr[b],xr[c];va,vd=xr[a],xr[d];pattern=(w>>24)&3
                if sub==0:
                    xr[a]=(va+(vb-vc if pattern&2 else vb+vc))&0xffffffff
                    xr[d]=(vd+(vb-vc if pattern&1 else vb+vc))&0xffffffff
                else:
                    xr[a]=(va-vb if pattern&2 else va+vb)&0xffffffff
                    xr[d]=(vd-vc if pattern&1 else vd+vc)&0xffffffff
            elif op==0x0a:
                assert (w>>22)&15==0
                vb,vc=xr[b],xr[c]
                xr[a]=(xr[a]+signed(vb>>16,16)*signed(vc>>16,16))&0xffffffff
                xr[d]=(xr[d]+signed(vb&65535,16)*signed(vc&65535,16))&0xffffffff
            elif op==0x0c:
                assert (w>>22)&15==0
                va,vb,vc=xr[a],xr[b],xr[c]
                lo=((va&65535)+signed(vb&65535,16)*signed(vc&65535,16))&65535
                hi=((va>>16)+signed(vb>>16,16)*signed(vc>>16,16))&65535
                xr[d]=lo|(hi<<16)
            elif op==0x3d:
                vb,vc=xr[b],xr[c];pattern=(w>>24)&3
                if pattern==2:
                    xr[a]=(vb&0xff00ff00)|((vc>>8)&255)|((vc>>8)&0xff0000)
                    xr[d]=(vc&0x00ff00ff)|((vb&255)<<8)|((vb&0xff0000)<<8)
                elif pattern==3:
                    xr[a]=(vb&0xffff0000)|(vc>>16)
                    xr[d]=((vb&65535)<<16)|(vc&65535)
                else:raise AssertionError('unmodelled shuffle '+str(pattern))
            else:raise AssertionError('unsupported MXU1 word '+hex(w))
        xr[0]=0
        uc.reg_write(UC_MIPS_REG_PC,address+4)
    uc.hook_add(UC_HOOK_CODE,hook,begin=0x83c00020+begin,end=0x83c00020+end-1)
    return state
