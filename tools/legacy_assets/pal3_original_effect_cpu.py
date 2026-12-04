"""Offline execution of the installed original effect math for asset baking.

No executable bytes are distributed with this module or with generated game
packs.  The caller supplies a locally captured, verified PAL3 image and its
own installed gbengine.dll.  Win32/UI/audio/file calls cannot run in Unicorn;
callers explicitly provide bounded resource adapters.  Unhandled calls fail.
"""
from __future__ import annotations

import hashlib
import struct
from pathlib import Path

import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_HOOK_MEM_INVALID
from unicorn.x86_const import (
    UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP,
    UC_X86_REG_FPCW, UC_X86_REG_FPTAG,
)

VERIFIED_IMAGE_SHA256 = "1ef09ab486a26de4933e1b88b6d4a5973b75056b741d30a9bfa19b3647c787b1"
# Second owned Steam capture of the same address layout. Keep an exact image
# allowlist: live captures contain process-specific data and are not binaries
# that can be shipped with the converter.
VERIFIED_IMAGES = frozenset((VERIFIED_IMAGE_SHA256,
    "e18eb8422e44dd87d78c78d7ee400e16319c83822cefdefd0d1b1ac0ce4ac559"))


class OriginalEffectCPU:
    """A fresh isolated x86 address space; no OS emulation or live process."""
    def __init__(self, runtime_image: Path, gbengine_dll: Path):
        data = runtime_image.read_bytes()
        if hashlib.sha256(data).hexdigest() not in VERIFIED_IMAGES:
            raise ValueError("unknown PAL3 runtime image; effect addresses are version specific")
        self.u = Uc(UC_ARCH_X86, UC_MODE_32)
        self.u.mem_map(0x400000, 0x14C0000)
        self.u.mem_write(0x400000, data)
        pe = pefile.PE(str(gbengine_dll))
        if pe.OPTIONAL_HEADER.ImageBase != 0x10000000 or pe.OPTIONAL_HEADER.SizeOfImage != 0x172000:
            raise ValueError("unsupported gbengine image layout")
        self.u.mem_map(0x10000000, 0x172000)
        self.u.mem_write(0x10000000, pe.get_memory_mapped_image())
        self.u.mem_map(0x20000000, 0x4000000)
        self.heap = 0x20000000
        self.u.mem_map(0x7F000000, 0x100000)
        self.u.mem_map(0, 0x10000)  # x86 exception-chain/TLS scratch, never host TLS
        self.u.reg_write(UC_X86_REG_FPCW, 0x37F)
        self.u.reg_write(UC_X86_REG_FPTAG, 0xFFFF)
        self.u.mem_write(0x1895560, b"\x01")  # color helper already constructed
        self._hooks = []
        self.intercept(0x55353B, self._malloc)
        self.patch_return(0x541D10, 0)  # delete/free: bounded monotonic offline arena
        self.patch_return(0x553041, 0)  # atexit is irrelevant to offline sampling
        self.u.hook_add(UC_HOOK_MEM_INVALID, self._invalid_memory)

    def read(self, address: int, size: int) -> bytes:
        return bytes(self.u.mem_read(address, size))

    def write(self, address: int, data: bytes):
        self.u.mem_write(address, data)

    def u32(self, address: int) -> int:
        return struct.unpack("<I", self.read(address, 4))[0]

    def f32(self, address: int) -> float:
        return struct.unpack("<f", self.read(address, 4))[0]

    def put_u32(self, address: int, value: int):
        self.write(address, struct.pack("<I", value & 0xFFFFFFFF))

    def put_f32(self, address: int, value: float):
        self.write(address, struct.pack("<f", value))

    def alloc(self, size: int) -> int:
        if not 0 <= size <= 0x4000000:
            raise ValueError(f"invalid offline allocation {size}")
        address = self.heap
        self.heap += max(16, (size + 15) & ~15)
        if self.heap > 0x24000000:
            raise MemoryError("original effect sampler exceeded its 64 MiB arena")
        return address

    def stack_arg(self, index: int) -> int:
        return self.u32(self.u.reg_read(UC_X86_REG_ESP) + 4 + index * 4)

    def return_from_hook(self, result: int = 0, cleanup: int = 0):
        stack = self.u.reg_read(UC_X86_REG_ESP)
        target = self.u32(stack)
        self.u.reg_write(UC_X86_REG_EAX, result & 0xFFFFFFFF)
        self.u.reg_write(UC_X86_REG_ESP, stack + 4 + cleanup)
        self.u.reg_write(UC_X86_REG_EIP, target)

    def intercept(self, address: int, function):
        def hook(_u, _address, _size, _data):
            function(self)
        self._hooks.append(self.u.hook_add(UC_HOOK_CODE, hook, begin=address, end=address))

    def patch_return(self, address: int, cleanup: int = 0):
        self.write(address, b"\xC2" + struct.pack("<H", cleanup))

    def _malloc(self, _cpu):
        self.return_from_hook(self.alloc(self.stack_arg(0)))

    def _invalid_memory(self, _u, access, address, size, _value, _data):
        raise RuntimeError(f"unhandled original call/memory {access} at {address:#x} "
                           f"size={size}, eip={self.u.reg_read(UC_X86_REG_EIP):#x}")

    def call(self, address: int, this: int = 0, args=(), *, instruction_limit=2_000_000) -> int:
        """Execute a thiscall/cdecl. Python floats become binary32 stack args."""
        words = [0x7F080000] + [
            struct.unpack("<I", struct.pack("<f", value))[0]
            if isinstance(value, float) else value & 0xFFFFFFFF for value in args
        ]
        stack = 0x7F0F0000 - len(words) * 4
        self.write(stack, struct.pack("<" + "I" * len(words), *words))
        self.u.reg_write(UC_X86_REG_ESP, stack)
        self.u.reg_write(UC_X86_REG_ECX, this)
        self.u.emu_start(address, 0x7F080000, count=instruction_limit)
        if self.u.reg_read(UC_X86_REG_EIP) != 0x7F080000:
            raise RuntimeError(f"original function {address:#x} exceeded instruction budget")
        return self.u.reg_read(UC_X86_REG_EAX)
