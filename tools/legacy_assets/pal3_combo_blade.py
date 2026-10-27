"""Bake original BladeMgr history indices/alpha, independent of equipment shape.

Geometry stays dynamic: the runtime transforms the actual equipped POL's
blade points at these past Action poses. All lifetime, sampling and alpha
updates execute the original gbengine routines in an isolated x86 image.
"""
from pathlib import Path
import json,struct
from pal3_original_effect_cpu import OriginalEffectCPU
from pal3_combo_actor import ACTOR_IDS
SEGMENT=struct.Struct('<HHHBBHHBBH')
SECTION=0x7001e

class OriginalBladeHistory:
    def __init__(self,runtime,engine):
        c=self.cpu=OriginalEffectCPU(runtime,engine)
        self.engine=c.alloc(0x210)
        self.manager=c.alloc(0x1790)
        self.points=c.alloc(32)
        self.ids=[c.alloc(16)for _ in range(10)]
        c.intercept(0x100e4b0d,lambda cpu:cpu.return_from_hook(cpu.alloc(cpu.stack_arg(0))))
        c.patch_return(0x100e4b99)
        c.intercept(0x1001d6d0,lambda cpu:cpu.return_from_hook(1,8))
        c.write(0x1015d388,struct.pack('<d',0.))
        c.call(0x1000ec20,self.manager,(self.engine,))
        for node in self.ids:
            self.register(node,0)
        self.lives=[.1]*5
    def register(self,node,tick):
        c=self.cpu
        c.write(self.points,struct.pack('<3fI3fI',float(tick),0.,0.,0xffffffff,
                                        float(tick),1.,0.,0xffffffff))
        c.call(0x1000ed80,self.manager,(self.points,2,node))
    def advance(self,tick,real_delta,poses,available):
        c=self.cpu
        c.write(self.engine+0x1f0,struct.pack('<2d',0.,real_delta))
        for slot,pose in enumerate(poses):
            for hand in range(2):
                node=self.ids[slot*2+hand]
                if pose['blade_life']!=self.lives[slot]:
                    c.call(0x1000ee90,self.manager,(node,float(pose['blade_life'])))
                c.call(0x1000eed0,self.manager,(node,float(pose['animation_rate'])))
            self.lives[slot]=pose['blade_life']
        c.call(0x1000ef60,self.manager)
        for slot,pose in enumerate(poses):
            for hand in range(2):
                if ((ACTOR_IDS[slot],pose['action'],hand) in available and
                    pose['right_weapon' if hand==0 else 'left_weapon'] and pose['alpha']>0):
                    self.register(self.ids[slot*2+hand],tick)
        result=[]
        for at in range(32):
            entry=self.manager+at*188;node=c.u32(entry)
            if not node:continue
            slot,hand=divmod(self.ids.index(node),2)
            count=c.u32(entry+0xb8)
            if count<3:continue
            vertices=c.u32(entry+4)
            for index in range(count-1):
                a=vertices+index*32;b=a+32
                new,old=round(c.f32(a)),round(c.f32(b))
                alpha_new,alpha_old=c.read(a+15,1)[0],c.read(b+15,1)[0]
                if new==old or not(alpha_new or alpha_old):continue
                if not(0<=old<=new<=tick):raise ValueError('invalid original blade history')
                result.append((ACTOR_IDS[slot],hand,new,old,alpha_new,alpha_old))
        return sorted(result)


def bake(research,install):
    samples=json.loads((research/'combo-actor-formation-samples.json').read_text(encoding='utf8'))
    clocks=json.loads((research/'combo-original-clocks.json').read_text(encoding='utf8'))
    weapons=json.loads((research/'combo-weapons.json').read_text(encoding='utf8'))
    available={(x['actor_id'],int(x['action'][1:]),x['hand'])for x in weapons['nodes']}
    result=bytearray();counts={}
    for combo,variants in sorted(samples.items(),key=lambda x:int(x[0])):
        history=OriginalBladeHistory(research/'pal3-full-runtime.bin',install/'gbengine.dll')
        start=len(result)
        for tick,(frame,clock) in enumerate(zip(variants[0],clocks[combo])):
            for actor,hand,new,old,alpha_new,alpha_old in history.advance(tick,clock['real_delta'],frame,available):
                result+=SEGMENT.pack(int(combo),tick,actor,hand,0,new,old,alpha_new,alpha_old,0)
        counts[combo]=(len(result)-start)//SEGMENT.size
        print('Original BladeMgr',combo,counts[combo],flush=True)
    (research/'combo-blade-history-section.bin').write_bytes(result)
    (research/'combo-blade-history-report.json').write_text(json.dumps(dict(counts=counts,stride=SEGMENT.size,bytes=len(result)),indent=2))

if __name__=='__main__':
    bake(Path('build/reports/original-effect-research'),Path('D:/Program Files (x86)/Steam/steamapps/common/PAL3'))
