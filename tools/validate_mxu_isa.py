"""Validate the port's delimited MXU leaves against its vetted JZ4740 subset.

Ingenic SIMD/DSP Instruction Set, Apr 2006 / Oct 2007, PDF pp. 2, 13-15:
JZ4740 supports Release-1; entries marked *1 require Release-2.
Manual SHA256: 38c6fc19029f872a76e5cb77ccf230099d645185f8bf1cff3c2f4769ed3a9ae0.
https://www.sccs.swarthmore.edu/users/16/mmcconv1/jz-simd-docs.pdf
Unknown extensions fail closed; this is a port subset, not a full ISA decoder.
"""
from pathlib import Path
import argparse,hashlib,json,struct

START=struct.pack('<I',0x50334d58)
END=struct.pack('<I',0x50334d59)

def classify(word):
    if word>>26!=28 or word&63==2:
        return 'MIPS32',True,''
    op=word&63;sub=(word>>22)&3
    if op==0x06:
        name={0:'S32SLT',1:'D16SLT'}.get((word>>18)&7,'comparison extension')
        return name,False,'requires MXU Release-2'
    if op==0x27:
        kind=(word>>18)&7
        if kind in (0,1):
            return ('D32SARW' if kind==0 else 'S32ALN'),False,'Release-1 instruction outside the vetted port subset'
        name={2:'S32ALNI',3:'S32LUI',4:'S32NOR',5:'S32AND',6:'S32OR',7:'S32XOR'}[kind]
        return name,False,'requires MXU Release-2'
    if op==0x19:
        if sub==0:return 'D32ACC',True,''
        return {1:'D32ACCM',2:'D32ASUM'}.get(sub,'invalid D32ACC encoding'),False,'requires MXU Release-2'
    if op==0x18:
        if sub==0:return 'D32ADD',True,''
        return 'D32ADDC',False,'requires MXU Release-2 or is invalid'
    if op==0x1c:
        if sub==0:return 'Q8ADDE',True,''
        return 'D8SUM/D8SUMC',False,'requires MXU Release-2'
    if op==0x07 and ((word>>18)&63)==6:return 'Q16SAT',True,''
    if op in (0x2e,0x2f) and ((word>>6)&31)<=16:return 'S32M2I/I2M',True,''
    known={0x10:'S32LDD',0x11:'S32STD',0x0a:'D16MAC',0x0c:'D16MADL',
           0x0e:'Q16ADD',0x30:'D32SLL',0x31:'D32SLR',0x32:'D32SARL',
           0x33:'D32SAR',0x34:'Q16SLL',0x35:'Q16SLR',0x36:'Q16SAR',0x3d:'S32SFL'}
    if op in known:return known[op],True,''
    return 'unreviewed MXU encoding',False,'not in vetted JZ4740 Release-1 subset'

def validate(payload):
    begin=payload.find(START)
    report=dict(ok=True,profile='JZ4740 MXU Release-1 vetted subset',instructions=0,rejected=[])
    if begin<0:return report
    end=payload.find(END,begin+4)
    if end<0 or begin%4 or end%4:
        raise ValueError('Malformed MXU code delimiters')
    report.update(begin=begin+4,end=end,validator_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest())
    for offset in range(begin+4,end,4):
        word=struct.unpack_from('<I',payload,offset)[0]
        name,allowed,reason=classify(word)
        if name!='MIPS32':report['instructions']+=1
        if not allowed:report['rejected'].append(dict(offset=offset,address=hex(0x83c00020+offset),word=hex(word),name=name,reason=reason))
    report['ok']=not report['rejected']
    return report

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('payload',type=Path);p.add_argument('--output',type=Path);a=p.parse_args()
    r=validate(a.payload.read_bytes());text=json.dumps(r,indent=2)+'\n'
    if a.output:a.output.write_text(text)
    print(text,end='');raise SystemExit(0 if r['ok'] else 1)
