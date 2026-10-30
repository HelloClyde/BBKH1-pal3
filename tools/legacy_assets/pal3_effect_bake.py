"""Sample original PAL3 visual class submissions, preserving original math."""
from __future__ import annotations
import struct
import io
from dataclasses import dataclass
from pathlib import Path
from pal3_original_effect_cpu import OriginalEffectCPU
from pal3_effect_retail import CLASS_BY_CRC, RetailTrack
from pal3_flex_effect import _TASK_FLOATS

@dataclass(frozen=True)
class BakedQuad:
    vertices: tuple[float, ...]
    uv: tuple[float, ...]
    color: int
    billboard: bool
    additive: bool
    ignore_z: bool
    resource_name: str

class OriginalVisualSampler:
    FUNCTIONS = {
        # size, constructor, configure, instantiate, add task, update, draw
        "quad": (0x10B0, 0x4D0CE0, 0x4D1090, 0x4D0EC0, 0x4D2080, 0x4D17D0, 0x4D1300),
        "cylinder": (0x10C4, 0x4C3C90, 0x4C4060, 0x4C3EC0, 0x4C48D0, 0x4C45A0, 0x4C4370),
        "explosive": (0x10C0, 0x4C6870, 0x4C6C10, 0x4C6A70, 0x4C7450, 0x4C7150, 0x4C6F20),
        "particle": (0x50, 0x4C88D0, 0x4C8A40, 0x4C8B80, 0x4C8E90, 0x4C8BF0, 0x4C8E10),
        "audio": (0x130, 0x4C1570, 0x4C2170, 0x4D33A0, 0x4C18D0, 0x4C29A0, 0x408BD0),
    }
    def __init__(self, runtime_image: Path, gbengine_dll: Path, database_bytes: bytes, archive=None):
        self.cpu = OriginalEffectCPU(runtime_image, gbengine_dll)
        self.database_bytes = database_bytes
        c = self.cpu
        # Only graphics-resource acquisition is replaced. Original geometry,
        # scheduler, atlas progression, matrix-stack and math functions execute.
        for address in (0x4D1F30, 0x4C52C0, 0x4C7CB0):
            c.patch_return(address, 4)
        self.manager, self.frame, self.matrix = c.alloc(64), c.alloc(4096), c.alloc(64)
        self.matrix_data = c.alloc(64 * 32)
        c.put_u32(self.matrix, self.matrix_data)
        c.call(0x100270D0, self.matrix)
        c.put_u32(self.manager, self.frame)
        c.put_u32(self.frame + 0xD8, self.matrix)
        for index in range(4): c.put_u32(self.manager + 8 + index * 4, index + 1)
        c.intercept(c.u32(0x56A580), self._render_allocate)
        c.intercept(c.u32(0x56A584), self._capture_quad)
        c.intercept(c.u32(0x56A404), self._capture_strip)
        self.captured = []
        self.capture_enabled = True
        self.track = None
        self.archive = archive
        self.files = {}
        self.textures = {}
        self.bound_texture = None
        self.sounds = []
        self.sound_handles = {}
        c.intercept(0x53DF70, self._sound_load)
        c.intercept(0x53E2E0, self._sound_play)
        c.write(0x1895561, b'\x01')
        if archive is not None:
            self._resource_adapters()

    def _render_allocate(self,c):
        c.return_from_hook(1,4)

    def _string(self, pointer):
        data = self.cpu.read(pointer, 1024)
        end = data.find(b"\0")
        if end < 0: raise ValueError("unbounded original string")
        return data[:end].decode("gbk")

    def _stub(self, cleanup, callback=None):
        address = self.cpu.alloc(16)
        self.cpu.patch_return(address, cleanup)
        if callback is not None: self.cpu.intercept(address, callback)
        return address

    def _resource_adapters(self):
        c = self.cpu
        # D3DX's optional performance/feature registry query has no OS backing.
        c.put_u32(0x56A000, self._stub(12, lambda cpu: cpu.return_from_hook(2, 12)))
        # Select the original scalar/x87 D3DX path, independent of host SIMD.
        c.put_u32(0x56A080, self._stub(4, lambda cpu: cpu.return_from_hook(0, 4)))
        c.put_u32(c.u32(0x56A598), c.alloc(64))
        c.intercept(c.u32(0x56A53C), self._file_open)
        c.intercept(c.u32(0x56A540), self._file_read)
        c.intercept(c.u32(0x56A548), lambda cpu: cpu.return_from_hook(1, 4))
        c.intercept(0x553082, self._sprintf)
        c.patch_return(c.u32(0x56A594), 4)
        vt = c.alloc(256)
        c.put_u32(self.frame, vt)
        c.put_u32(vt + 8, self._stub(4, self._texture_load))
        c.put_u32(vt + 0x3C, self._stub(0))
        c.put_u32(0xBFDA60, self.frame)
        dev, dvt = c.alloc(64), c.alloc(512)
        c.put_u32(self.frame + 0x718, dev)
        c.put_u32(self.frame + 0xC8, c.alloc(64))
        c.put_u32(dev, dvt)
        for offset, cleanup in ((0x170,8),(0x164,8),(0xE4,12),(0x10C,16),(0x114,16)):
            c.put_u32(dvt+offset, self._stub(cleanup))
        c.put_u32(dvt + 0x104, self._stub(12, self._texture_bind))
        c.put_u32(dvt + 0x14C, self._stub(20, self._capture_particle))
        c.intercept(c.u32(0x56A3E0), lambda cpu: cpu.return_from_hook(self.matrix_data + cpu.u32(self.matrix+8)*64))
        identity = c.alloc(64)
        c.write(identity, struct.pack('<16f',1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1))
        c.intercept(c.u32(0x56A3D8), lambda cpu: cpu.return_from_hook(identity))
        for entry,cleanup in ((0x56A3DC,0),(0x56A3D4,4),(0x56A3D0,0)):
            c.patch_return(c.u32(entry), cleanup)

    def _file_open(self, c):
        name = self._string(c.stack_arg(0)).replace('\\','/').lower()
        data = self.archive.read(name)
        handle = len(self.files)+1
        self.files[handle] = [data, 0]
        c.return_from_hook(handle, 8)

    def _file_read(self, c):
        destination, size, handle = (c.stack_arg(i) for i in range(3))
        data, offset = self.files[handle]
        if offset + size > len(data): raise ValueError("original PAR parser read beyond member")
        c.write(destination, data[offset:offset+size])
        self.files[handle][1] += size
        c.return_from_hook(size, 12)

    def _sprintf(self, c):
        destination, fmt = c.stack_arg(0), self._string(c.stack_arg(1))
        if fmt == '%s\\%s':
            text = fmt % (self._string(c.stack_arg(2)), self._string(c.stack_arg(3)))
        elif fmt == '%s%03d':
            text = fmt % (self._string(c.stack_arg(2)), c.stack_arg(3))
        else: raise ValueError(f"unsupported original formatting {fmt!r}")
        encoded = text.encode('gbk')
        c.write(destination, encoded+b'\0')
        c.return_from_hook(len(encoded))

    def _sound_load(self, c):
        name = self._string(c.stack_arg(0))
        handle = c.alloc(16)
        self.sound_handles[handle] = name
        c.return_from_hook(handle)  # caller uses cdecl cleanup

    def _sound_play(self, c):
        from unicorn.x86_const import UC_X86_REG_ECX
        self.sounds.append(self.sound_handles[c.u.reg_read(UC_X86_REG_ECX)])
        c.return_from_hook(0,8)

    def _texture_load(self, c):
        from PIL import Image
        name = self._string(c.stack_arg(0)).replace('\\','/').lower()
        if name.endswith('.tga'): name = name[:-4]+'.dds'
        source = self.archive.read(name)
        with Image.open(io.BytesIO(source)) as im: width,height=im.size
        texture = c.alloc(128)
        c.put_u32(texture+0x54, texture)
        self.textures[texture] = name
        # PAR texture definition retains the original atlas dimensions itself.
        c.return_from_hook(texture, 4)

    def _texture_bind(self, c):
        self.bound_texture = self.textures[c.stack_arg(2)]
        c.return_from_hook(0, 12)

    def _capture_particle(self, c):
        if not self.capture_enabled:
            c.return_from_hook(0,20)
            return
        _device, primitive, count, pointer, stride = (c.stack_arg(i) for i in range(5))
        if (primitive,count,stride) != (6,2,24): raise ValueError("unsupported particle primitive")
        rows = [struct.unpack('<3fI2f',c.read(pointer+24*i,24)) for i in range(4)]
        if len(set(row[3] for row in rows)) != 1: raise ValueError("particle corner colors differ")
        self.captured.append(BakedQuad(tuple(v for row in rows for v in row[:3]),
            (rows[0][4],rows[0][5],rows[2][4],rows[2][5]),rows[0][3],
            True,True,False,self.bound_texture))
        c.return_from_hook(0,20)

    def _capture(self, uniform_color=None):
        if not self.capture_enabled:return
        c = self.cpu
        pointer, count = c.stack_arg(0), c.stack_arg(1)
        if count > 16384:
            raise ValueError(f"unbounded original quad count {count}")
        matrix = struct.unpack("<16f", c.read(self.matrix_data + c.u32(self.matrix + 8) * 64, 64))
        for index in range(count):
            values = struct.unpack("<16fI", c.read(pointer + index * 68, 68))
            vertices = []
            for offset in range(0, 12, 3):
                xyz = (*values[offset:offset+3], 1.0)
                vertices.extend(sum(xyz[k] * matrix[k * 4 + j] for k in range(4)) for j in range(3))
            effect = self.track.effect
            self.captured.append(BakedQuad(tuple(vertices), tuple(values[12:16]),
                values[16] if uniform_color is None else uniform_color,
                CLASS_BY_CRC[effect.class_crc] == "quad" and effect.billboard,
                effect.additive, effect.ignore_z,effect.resource_name))

    def _capture_quad(self, cpu):
        self._capture()
        cpu.return_from_hook(0, 16)

    def _capture_strip(self, cpu):
        self._capture(cpu.stack_arg(4))
        cpu.return_from_hook(0, 20)

    def create(self, track: RetailTrack):
        c = self.cpu
        kind = CLASS_BY_CRC[track.effect.class_crc]
        functions = self.FUNCTIONS[kind]
        obj, typ = c.alloc(functions[0]), c.alloc(280)
        offset = track.effect.index * 280
        c.write(typ, self.database_bytes[offset:offset+280])
        c.call(functions[1], obj)
        c.put_u32(obj + 4, self.manager)
        c.call(functions[2], obj, [typ])
        c.call(functions[3], obj, [typ, *track.offset])
        for task in track.tasks:
            pointer = c.alloc(124)
            c.write(pointer, _TASK_FLOATS.pack(*task.values, task.required_loops,
                task.create_time_slot, 1, task.create_new, task.modify_last,
                task.y_stretch_speed, *task.reserved))
            c.call(functions[4], obj, [pointer])
        return obj, functions

    def sample(self, track: RetailTrack, instance, seconds: float):
        obj, functions = instance
        self.track = track
        self.captured = []
        self.sounds = []
        self.cpu.call(functions[5], obj, [float(seconds)])
        self.cpu.call(functions[6], obj)
        if self.cpu.u32(self.matrix + 8) != 0:
            raise ValueError("original visual left an unbalanced matrix stack")
        return tuple(self.captured)
