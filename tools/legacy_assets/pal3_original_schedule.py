"""Execute retail manager, controllers and resource-only adapted lifecycles.

The original 4ce340 creates group objects/tasks, 4cdb70 dispatches slots, and
4c2f30 callback executes. All original class schedulers and update math run.
Only resource/GPU/actor clip/alpha/camera-play interfaces are adapted: none
of those adapted return values controls these authored tasks' lifecycles.
The factory mirrors 4cdca0's same-type completed-object reuse, preserving its
controller clock; it does not release arbitrary completed slots prematurely.
"""
from __future__ import annotations
import struct
from pal3_original_effect_cpu import OriginalEffectCPU
from pal3_effect_retail import CLASS_BY_CRC,COMBO_ROOTS,read_retail_database
from unicorn.x86_const import UC_X86_REG_ECX,UC_X86_REG_EIP


class OriginalGroupSchedule:
    def __init__(self,runtime,dll,database,*,visual_factory=None,instruction_limit=2_000_000):
        from pal3_effect_bake import OriginalVisualSampler
        from pal3_formats import CpkArchive,LzoDecoder
        from pal3_convert import locate_lzo
        archive=CpkArchive(dll.parent/'basedata/basedata.cpk',LzoDecoder(locate_lzo(None)))
        self.visual=(visual_factory or OriginalVisualSampler)(runtime,dll,database,archive)
        self.cpu=self.visual.cpu
        self.database=read_retail_database(database)
        self.database_bytes=database
        self.instruction_limit=instruction_limit
        self.types=self.database.types_by_crc
        c=self.cpu
        c.write(0x1895561,b'\x01')
        c.write(0xec9e70,database[1324*280:])
        self.manager=c.alloc(0xa940)
        c.write(self.manager,c.read(self.visual.manager,64))
        self.visual.manager=self.manager
        self.frame=c.alloc(0x100)
        c.put_u32(self.manager+4,self.frame)
        c.put_f32(self.frame+0x6c,1.)
        c.write(0x51308f,b'\x5e\xc2\x08\x00')
        c.intercept(0x513600,self._speed)
        stage=c.alloc(0x80);c.put_u32(self.frame+0x14,stage)
        self.stage=stage
        c.put_u32(stage+0x10,c.alloc(0x69010))
        for slot in range(11):c.put_u32(stage+0x18+slot*4,c.alloc(0x1a10))
        for address,cleanup in ((0x50ac50,8),(0x50acf0,4),(0x50aa60,4),(0x50ab10,8),(0x505770,4),(0x505800,0)):
            c.patch_return(address,cleanup)
        one=c.alloc(4);c.put_f32(one,1.)
        c.write(0x50aae0,b'\xd9\x05'+struct.pack('<I',one)+b'\xc3')
        self.functions=dict(self.visual.FUNCTIONS)
        self.functions.update({
            'callback':(0x100,0x4c27d0,0x4c0650,0x4c2930,0x4c2d00,0x4c29a0,0),
            'time':(0x100,0x4d4ea0,0x4c0650,0x4d33a0,0x4d51b0,0x4d4fc0,0),
            'action':(0x100,0x4c04c0,0x4c0650,0x4c0640,0x4c09e0,0x4c0740,0),
            'camera':(0x100,0x4c3450,0x4c0650,0x4d33a0,0x4c3770,0x4c3570,0),
            'quake':(0x100,0x4d3280,0x4c0650,0x4d33a0,0x4d33b0,0x4c29a0,0),
            # CEffModel is a stage/model controller. Its retail Draw slot is
            # the no-op 0x408bd0; preserve its original task/update lifecycle.
            'model':(0x68,0x4cfc70,0x4cfeb0,0x4cfe20,0x4d03b0,0x4cffb0,0x408bd0),
        })
        self.records=[];self.groups=[];self.group=None;self.tick=0;self.seconds=0.
        self.null=c.alloc(16);c.patch_return(self.null)
        self.add=c.alloc(16);c.intercept(self.add,self._add_task)
        self.update=c.alloc(16);c.intercept(self.update,self._update)
        self.vtable=c.alloc(64)
        for offset in range(0,64,4):c.put_u32(self.vtable+offset,self.null)
        c.put_u32(self.vtable+0x14,self.update);c.put_u32(self.vtable+0x30,self.add)
        c.intercept(0x4ce340,self._enter_group)
        c.intercept(0x4cdca0,self._create)
        for update in {functions[5]for functions in self.functions.values()}:
            c.intercept(update,self._record_update)
        self.by_object={}
        self.slot_objects=[]

    def _enter_group(self,c):
        origin=struct.unpack('<3f',struct.pack('<3I',*(c.stack_arg(i) for i in range(1,4))))
        self.group={'group_id':c.stack_arg(0),'origin':origin,'created_tick':self.tick,
                    'created_game_seconds':self.seconds,'instance':len(self.groups)+1,'object_count':0}
        self.groups.append(self.group)

    def _create(self,c):
        effect=self.types[c.stack_arg(0)]
        kind=CLASS_BY_CRC[effect.class_crc]
        functions=self.functions[kind]
        reuse=None
        for index,obj in enumerate(self.slot_objects):
            slot=self.manager+0x91c+index*20
            if c.u32(slot+4)==effect.type_crc and c.read(slot+13,1)==b'\x01':
                reuse=self.by_object[obj];break
        else:
            index=len(self.slot_objects);obj=c.alloc(functions[0]);self.slot_objects.append(obj)
        record={**self.group,'object_index':self.group['object_count'],'type_crc':effect.type_crc,
                'class_name':CLASS_BY_CRC[effect.class_crc],'manager_slot':index,
                'first_update_tick':None,'tasks':[]}
        if reuse is not None:
            record['reused_previous_record']=self.records.index(reuse)
            record['reused_clock']=c.f32(obj+0x10)
        self.group['object_count']+=1
        self.records.append(record);self.by_object[obj]=record
        slot=self.manager+0x91c+index*20
        c.put_u32(slot,effect.class_crc);c.put_u32(slot+4,effect.type_crc)
        c.put_u32(slot+8,c.stack_arg(1));c.write(slot+12,b'\x01\x00\x00\x00');c.put_u32(slot+16,obj)
        # Run original construction inside the existing x86 call stack.
        typ=c.alloc(280)
        c.write(typ,self.database_bytes[effect.index*280:(effect.index+1)*280])
        thunk=c.alloc(256);code=bytearray(b'\x60')
        def call(addr,args):
            for arg in reversed(args):code.extend(b'\x68'+struct.pack('<I',arg))
            code.extend(b'\xb9'+struct.pack('<I',obj))
            code.extend(b'\xe8'+struct.pack('<i',addr-(thunk+len(code)+5)))
        if reuse is None:call(functions[1],[])
        code.extend(b'\xc7\x05'+struct.pack('<II',obj+4,self.manager))
        if reuse is None:call(functions[2],[typ])
        call(functions[3],[typ,*(c.stack_arg(i) for i in range(2,5))])
        code.extend(b'\x61\xb8'+struct.pack('<I',index)+b'\xc2\x14\x00')
        c.write(thunk,bytes(code));c.u.reg_write(UC_X86_REG_EIP,thunk)

    def _add_task(self,c):
        record=self.by_object[c.u.reg_read(UC_X86_REG_ECX)]
        record['tasks'].append(c.read(c.stack_arg(0),124).hex())
        c.return_from_hook(0,4)

    def _update(self,c):
        self._record_update(c)
        c.return_from_hook(0,4)

    def _record_update(self,c):
        record=self.by_object[c.u.reg_read(UC_X86_REG_ECX)]
        if record['first_update_tick'] is None:
            record['first_update_tick']=self.tick
            record['first_update_game_seconds']=struct.unpack('<f',struct.pack('<I',c.stack_arg(0)))[0]

    def _speed(self,c):
        c.put_u32(self.frame+0x6c,c.stack_arg(0))
        c.return_from_hook(0,4)

    def run_clock(self,combo,duration,after_frame=None,*,root_group=None,before_frame=None):
        c=self.cpu
        c.call(0x4ce340,self.manager,[COMBO_ROOTS[combo] if root_group is None else root_group,0.,0.,0.,1])
        rows=[]
        for tick in range(30*120):
            self.tick=tick
            if tick:c.call(0x513060,self.frame,struct.unpack('<2I',struct.pack('<d',1./30)))
            self.seconds=c.f32(self.frame+0x50)
            self.visual.sounds=[]
            if before_frame is not None:before_frame(self)
            c.call(0x4cdb70,self.manager,[float(self.seconds)],instruction_limit=self.instruction_limit)
            for obj,record in self.by_object.items():
                if c.read(obj+8,1)==b'\x01' and 'ended_tick' not in record:
                    record['ended_tick']=tick
            rows.append(dict(tick=tick,real_seconds=c.f32(self.frame+0x68),
                game_seconds=self.seconds,real_delta=struct.unpack('<d',c.read(self.frame+0x58,8))[0],
                game_delta=struct.unpack('<d',c.read(self.frame+0x40,8))[0],scale=c.f32(self.frame+0x6c)))
            if after_frame is not None:after_frame(self,rows[-1])
            else:
                # Execute the exact draw lifecycle as in the visual baker,
                # but skip copying submitted geometry out of x86 memory.
                self.visual.capture_enabled=False
                for obj in self.slot_objects:
                    kind=self.by_object[obj]['class_name']
                    if kind in self.visual.FUNCTIONS:
                        c.call(self.functions[kind][6],obj)
            if self.seconds+1e-6>=duration and all('ended_tick'in r for r in self.records):
                return rows,self.records
        raise ValueError('original manager timeline exceeded 120 seconds')

    def run(self,combo,clock):
        self.cpu.call(0x4ce340,self.manager,[COMBO_ROOTS[combo],0.,0.,0.,1])
        for row in clock:
            self.tick=row['tick'];self.seconds=row['game_seconds']
            self.cpu.call(0x4cdb70,self.manager,[float(self.seconds)])
        return self.records

    def run_scene_clock(self,group,duration,after_frame):
        """Execute SceneCombatEffect itself, including group275's 9.5s rearm.

        Its update starts a new group after completion (4b7340), except275
        which deliberately overlaps successive groups. No host loop policy
        substitutes for the original field object's state machine.
        """
        c=self.cpu;c.put_u32(0xbfda78,self.manager)
        # Original 4d58a0 initializes the generated group-handle counter to1.
        # Handle0 is invalid for 4ce580; starting at0 duplicates the first FX.
        c.put_u32(0x1895980,1)
        obj=c.alloc(0x74);c.call(0x4b72e0,obj);c.call(0x4b73d0,obj,[group])
        c.call(0x4b73f0,obj,[0.,0.,0.]);rows=[]
        for tick in range(round(duration*30)):
            self.tick=tick
            if tick:c.call(0x513060,self.frame,struct.unpack('<2I',struct.pack('<d',1/30)))
            self.seconds=c.f32(self.frame+0x50);self.visual.sounds=[]
            c.call(0x4b7340,obj,[1/30]);c.call(0x4cdb70,self.manager,[float(self.seconds)])
            row=dict(tick=tick,game_seconds=self.seconds)
            rows.append(row)
            if after_frame(self,row):break
        return rows,self.records
