"""Owner-supplied retail field-effect submissions, with GPU resources adapted.

Original x86 code only runs offline. Exported meshes, clocks, colors and atlas
coordinates are data; no executable bytes are included in the sidecar pack.
"""
import struct
import io
import pefile
from PIL import Image
from pal3_effect_bake import OriginalVisualSampler,BakedQuad

class OriginalFieldSampler(OriginalVisualSampler):
    FUNCTIONS=dict(OriginalVisualSampler.FUNCTIONS,
        grid=(0x10b8,0x4c9550,0x4c98f0,0x4c9750,0x4ca1d0,0x4c9ed0,0x4c9ca0),
        shock=(0x10b0,0x4d3870,0x4d3ad0,0x4d3a50,0x4d4340,0x4d3dc0,0x4d4110),
        meteor=(0x10d0,0x4cb3a0,0x4cb800,0x4cb5e0,0x4cc290,0x4cbfc0,0x4cbc50))
    def __init__(self,runtime,engine,archive,database_bytes=b''):
        super().__init__(runtime,engine,database_bytes,archive)
        c=self.cpu
        c.put_u32(0x101379a8,self.frame)  # gbParticle's default graphics frame
        c.intercept(0x10030a00,self._file_seek)
        c.intercept(0x10030be0,lambda cpu:cpu.return_from_hook(len(self.files[cpu.stack_arg(0)][0]),4))
        c.intercept(0x10030b80,lambda cpu:cpu.return_from_hook(self.files[cpu.stack_arg(0)][1],4))
        self.render_queue=[]
        c.intercept(0x10014d10,self._enqueue)
        self.vertex_buffer=c.alloc(64);vt=c.alloc(64)
        c.put_u32(self.vertex_buffer,vt)
        c.put_u32(vt+0x0c,self._stub(4,self._vertex_lock))
        c.put_u32(vt+0x14,self._stub(12,self._vertex_draw))
        self.vertex_data=0;self.vertex_count=0
        # gbObject base construction and resource handles have no OS backing.
        # The original draw/update math, matrix stack and parameters do execute.
        c.put_u32(0x56a3b0,self._stub(0))
        c.put_u32(0x56a590,self._stub(8,lambda cpu:cpu.return_from_hook(1,8)))
        c.put_u32(0x56a500,self._stub(0))
        c.put_u32(0x56a504,self._stub(12))
        for address,cleanup in ((0x56a400,0),(0x56a3fc,4),(0x56a3f8,0)):
            c.put_u32(address,self._stub(cleanup))
        # Isolated single-thread particle pools retain their original allocator;
        # Win32 critical sections only protect that offline arena.
        pe=pefile.PE(str(engine))
        self.heap_sizes={};self.tls={}
        for module in pe.DIRECTORY_ENTRY_IMPORT:
            for item in module.imports:
                if item.name in (b'EnterCriticalSection',b'LeaveCriticalSection',
                                 b'InitializeCriticalSection',b'DeleteCriticalSection'):
                    c.put_u32(item.address,self._stub(4))
                elif item.name==b'HeapAlloc':
                    c.put_u32(item.address,self._stub(12,self._heap_alloc))
                elif item.name==b'HeapReAlloc':
                    c.put_u32(item.address,self._stub(16,self._heap_realloc))
                elif item.name==b'HeapFree':
                    c.put_u32(item.address,self._stub(12,lambda cpu:cpu.return_from_hook(1,12)))
                elif item.name==b'VirtualAlloc':
                    c.put_u32(item.address,self._stub(16,self._virtual_alloc))
                elif item.name==b'VirtualFree':
                    c.put_u32(item.address,self._stub(12,lambda cpu:cpu.return_from_hook(1,12)))
                elif item.name in (b'GetLastError',b'SetLastError'):
                    c.put_u32(item.address,self._stub(0 if item.name==b'GetLastError' else 4))
                elif item.name==b'TlsGetValue':
                    c.put_u32(item.address,self._stub(4,lambda cpu:cpu.return_from_hook(self.tls.get(cpu.stack_arg(0),0),4)))
                elif item.name==b'TlsSetValue':
                    c.put_u32(item.address,self._stub(8,self._tls_set))
                elif item.name==b'GetCurrentThreadId':
                    c.put_u32(item.address,self._stub(0,lambda cpu:cpu.return_from_hook(1)))
        self.draw_context=c.alloc(0x60)
        c.write(self.draw_context+0x20,struct.pack('<16f',*(1. if i%5==0 else 0. for i in range(16))))
        self.effect=None

    def _tls_set(self,c):
        self.tls[c.stack_arg(0)]=c.stack_arg(1);c.return_from_hook(1,8)

    def _enqueue(self,c):
        pointer=c.alloc(0x70);obj=c.stack_arg(0)
        c.write(pointer+0x20,c.read(self.matrix_data+c.u32(self.matrix+8)*64,64))
        c.put_u32(pointer,obj);self.render_queue.append((obj,pointer))
        if len(self.render_queue)>4096:raise ValueError('unbounded original render queue')
        c.return_from_hook(pointer,4)

    def _vertex_lock(self,c):
        count=c.stack_arg(0)
        if count>24576 or count%6:raise ValueError('unsupported original particle triangle list')
        self.vertex_count=count;self.vertex_data=c.alloc(count*24)
        c.return_from_hook(self.vertex_data,4)

    def _render_allocate(self,c):
        c.return_from_hook(self.vertex_buffer,4)

    def _vertex_draw(self,c):
        if not self.capture_enabled:c.return_from_hook(0,12);return
        material=c.stack_arg(2);texture=c.u32(material)
        name=self.textures[texture]
        for i in range(0,self.vertex_count,6):
            rows=[struct.unpack('<3fI2f',c.read(self.vertex_data+(i+j)*24,24)) for j in (0,1,2,5)]
            if len({r[3] for r in rows})!=1:raise ValueError('nonuniform original particle color')
            self.captured.append(BakedQuad(tuple(v for r in rows for v in r[:3]),
                (rows[0][4],rows[0][5],rows[2][4],rows[2][5]),rows[0][3],True,True,False,name))
        c.return_from_hook(0,12)

    def _heap_alloc(self,c):
        size=c.stack_arg(2);pointer=c.alloc(size);self.heap_sizes[pointer]=size
        c.return_from_hook(pointer,12)

    def _virtual_alloc(self,c):
        pointer,size=c.stack_arg(0),c.stack_arg(1)
        if pointer:
            if not 0x20000000<=pointer<=pointer+size<=c.heap:raise ValueError('unowned offline commit')
        else:
            c.heap=(c.heap+65535)&~65535;pointer=c.alloc((size+65535)&~65535)
        c.return_from_hook(pointer,16)

    def _heap_realloc(self,c):
        old,size=c.stack_arg(2),c.stack_arg(3)
        if old and old not in self.heap_sizes:raise ValueError(f'unknown original heap block {old:x}')
        pointer=c.alloc(size);self.heap_sizes[pointer]=size
        if old:c.write(pointer,c.read(old,min(size,self.heap_sizes[old])))
        c.return_from_hook(pointer,16)

    def _sprintf(self,c):
        fmt=self._string(c.stack_arg(1))
        if fmt.startswith('EffectScn\\') and ('%02d' in fmt or '%03d' in fmt):
            text=fmt%c.stack_arg(2);raw=text.encode('ascii')
            c.write(c.stack_arg(0),raw+b'\0');c.return_from_hook(len(raw))
        else:super()._sprintf(c)

    def _file_read(self,c):
        destination,size,handle=(c.stack_arg(i) for i in range(3))
        data,offset=self.files[handle]
        if size==0xffffffff:size=len(data)-offset
        if size>0x1000000:raise ValueError(f'unbounded original resource read {size:x} at {offset:x}/{len(data):x}')
        block=data[offset:offset+size];c.write(destination,block)
        self.files[handle][1]+=len(block);c.return_from_hook(len(block),12)

    def _file_seek(self,c):
        handle,offset,origin=(c.stack_arg(i) for i in range(3))
        if offset&0x80000000:offset-=0x100000000
        data,current=self.files[handle]
        if origin not in (1,2,3):raise ValueError('unknown retail seek origin')
        result=(0,current,len(data))[origin-1]+(offset if origin!=3 else -offset)
        if not 0<=result<=len(data):raise ValueError(f'retail resource seek {handle}/{offset}/{origin}: {current}->{result}/{len(data)}')
        self.files[handle][1]=result;c.return_from_hook(0,12)

    def _texture_load(self,c):
        name=self._string(c.stack_arg(0)).replace('\\','/').lower()
        candidates=[name,name.rsplit('.',1)[0]+'.dds']
        if name.startswith('partexture/'):
            candidates=[prefix+p for prefix in ('effect/gbparticle/','effect/') for p in candidates]
        name=next((p for p in candidates if p in self.archive.entries),name)
        source=self.archive.read(name)
        with Image.open(io.BytesIO(source)) as image:width,height=image.size
        texture=c.alloc(128);c.put_u32(texture+0x54,texture)
        self.textures[texture]=name;c.return_from_hook(texture,4)

    def _capture_quad(self,c):
        if not self.capture_enabled:c.return_from_hook(0,16);return
        pointer,count,_,material=(c.stack_arg(i) for i in range(4))
        if count>4096:raise ValueError('unbounded field draw')
        texture=c.u32(material)
        if texture in self.textures:name=self.textures[texture]
        elif self.track:name=self.track.effect.resource_name
        else:raise ValueError('unknown original field texture')
        matrix=struct.unpack('<16f',c.read(self.matrix_data+c.u32(self.matrix+8)*64,64))
        for i in range(count):
            values=struct.unpack('<16fI',c.read(pointer+i*68,68));vertices=[]
            for j in range(0,12,3):
                xyz=(*values[j:j+3],1.)
                vertices.extend(sum(xyz[k]*matrix[k*4+h] for k in range(4)) for h in range(3))
            if self.effect is None:
                e=self.track.effect
                from pal3_effect_retail import CLASS_BY_CRC
                # Meteor.Draw transforms each centre into view space, resets
                # the render matrix and expands XY corners there (0x4cbc50).
                # The offline view is identity; retain that facing contract.
                kind=CLASS_BY_CRC[e.class_crc]
                billboard=kind=='meteor' or (kind=='quad' and e.billboard)
                additive,ignore=e.additive,e.ignore_z
            else:billboard,additive,ignore=self.effect=='fire',True,False
            self.captured.append(BakedQuad(tuple(vertices),tuple(values[12:16]),values[16],billboard,additive,ignore,name))
        c.return_from_hook(0,16)

    def create_fire(self,variant):
        if variant not in range(5):raise ValueError('unknown retail fire variant')
        c=self.cpu;obj=c.alloc(0x100);self.effect='fire'
        c.call(0x4b74a0,obj);c.call(0x4b7980,obj,[variant])
        return obj

    def fire_frame(self,obj,delta=1/30):
        c=self.cpu;self.captured=[]
        c.call(0x4b7b60,obj,[float(delta)])
        c.put_u32(obj+0xa8,c.u32(obj+0x68+c.u32(obj+0x5c)*4))
        c.call(0x4b7650,obj,[self.draw_context])
        if c.u32(self.matrix+8):raise ValueError('field draw matrix stack imbalance')
        return tuple(self.captured)

    def create_scene_effect(self,kind):
        c=self.cpu;self.effect=kind
        ctor,init,size={'save':(0x4b7c30,0x4b7d30,0x424),
                        'portal':(0x4bee60,0x4befb0,0x58dc0),
                        'fog':(0x4bd830,0x4bd880,0x60)}[kind]
        obj=c.alloc(size);c.call(ctor,obj);c.call(init,obj,[0]);return obj

    def scene_effect_frame(self,obj,kind,delta=1/30):
        c=self.cpu;self.captured=[];self.effect=kind
        update,draw={'save':(0x4b7f60,0x4b80c0),'portal':(0x4bf4f0,0x4bf260),
                     'fog':(0x4bd900,0x4bd950)}[kind]
        seconds=struct.unpack('<d',c.read(self.frame+0x1f8,8))[0]
        c.write(self.frame+0x1f0,struct.pack('<2d',seconds,seconds+delta))
        c.call(update,obj,[float(delta)]);c.call(draw,obj,[self.draw_context])
        pending=self.render_queue;self.render_queue=[]
        for target,info in pending:c.call(c.u32(c.u32(target)+4),target,[info])
        if c.u32(self.matrix+8):raise ValueError('scene effect matrix stack imbalance')
        return tuple(self.captured)
