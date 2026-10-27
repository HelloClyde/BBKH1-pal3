"""Record retail battle UI construction without launching or modifying PAL3.

The mapped executable is private local research input, never a release asset.
Only UI allocation, texture assignment and rectangle calls are intercepted.
"""
from pathlib import Path
import argparse
import hashlib
import json
import struct
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

ROOT = Path(__file__).resolve().parents[1]


def record(image, entry):
    raw = image.read_bytes()
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(0, 0x1000)
    uc.mem_map(0x400000, (len(raw) + 4095) & ~4095)
    uc.mem_write(0x400000, raw)
    uc.mem_map(0x3000000, 0x800000)
    uc.mem_map(0x7000000, 0x200000)
    cursor = 0x3010000
    objects = {}
    calls = []

    def words(addr, n):
        return struct.unpack('<' + 'I' * n, bytes(uc.mem_read(addr, n * 4)))

    def allocate():
        nonlocal cursor
        ptr = cursor
        cursor += 0x1000
        uc.mem_write(ptr, struct.pack('<I', 0x3008000))
        objects[ptr] = dict(address=hex(ptr), images=[], properties={})
        return ptr

    for slot in range(64):
        uc.mem_write(0x3008000 + slot * 4, struct.pack('<I', 0x3009000 + slot * 16))

    def finish(count, result=1):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ret, = words(sp, 1)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + count)
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_EIP, ret)

    def hook(_uc, address, size, _data):
        sp = uc.reg_read(UC_X86_REG_ESP)
        ecx = uc.reg_read(UC_X86_REG_ECX)
        if address == 0x300fff0:
            uc.emu_stop()
        elif address in (0x51cb60, 0x51cc20, 0x51d290, 0x51d340, 0x51d3f0, 0x51d4a0, 0x51d610):
            destination, = words(sp + 4, 1)
            obj = allocate()
            objects[obj]['factory'] = hex(address)
            uc.mem_write(destination, struct.pack('<I', obj))
            finish(0 if address >= 0x51d000 else 4)
        elif address == 0x55353b:
            finish(0, allocate())
        elif address in (0x4422e0, 0x442d00, 0x43df10):
            finish(0, ecx)
        elif address in (0x4426b0, 0x43fa00, 0x43fae0, 0x43aa00, 0x4425d0, 0x43fbc0, 0x440ce0):
            ptr, flags = words(sp + 4, 2)
            name = bytes(uc.mem_read(ptr, 200)).split(b'\0')[0].decode('gbk')
            objects[ecx]['images'].append(dict(method=hex(address), path=name.replace('\\', '/').lower(), flags=flags))
            finish(8)
        elif address == 0x519a10:
            destination, ident, rect, ptr = words(sp + 4, 4)
            obj = allocate()
            uc.mem_write(destination, struct.pack('<I', obj))
            name = bytes(uc.mem_read(ptr, 200)).split(b'\0')[0].decode('gbk').replace('\\', '/').lower()
            objects[obj].update(id=ident, rect=list(struct.unpack('<4i', bytes(uc.mem_read(rect, 16)))), parent=hex(ecx))
            objects[obj]['images'].append(dict(method=hex(address), path=name, flags=0))
            finish(16)
        elif address == 0x445fe0:
            destination, = words(sp + 4, 1)
            uc.mem_write(destination, struct.pack('<4i', *objects[ecx]['rect']))
            finish(4, destination)
        elif address == 0x445b90:
            ident, rect, parent = words(sp + 4, 3)
            objects[ecx] = dict(address=hex(ecx), id=ident,
                                rect=list(struct.unpack('<4i', bytes(uc.mem_read(rect, 16)))),
                                parent=hex(parent), images=[], properties={})
            uc.mem_write(ecx, struct.pack('<I', 0x3008000))
            finish(12)
        elif address in (0x446020, 0x43fca0, 0x43fd20, 0x43fdb0, 0x43fdc0,
                         0x43fdd0, 0x43fde0, 0x43fdf0, 0x4427a0, 0x43fec0,
                         0x43fd90, 0x445e70, 0x446010):
            objects[ecx]['properties'][hex(address)] = words(sp + 4, 1)[0]
            finish(4)
        elif 0x3009000 <= address < 0x3009400:
            slot = (address - 0x3009000) // 16
            if slot in (4, 7):
                ident, rect, parent = words(sp + 4, 3)
                objects[ecx].update(id=ident, rect=list(struct.unpack('<4i', bytes(uc.mem_read(rect, 16)))), parent=hex(parent))
                if slot == 7:
                    ptr, flags = words(sp + 16, 2)
                    name = bytes(uc.mem_read(ptr, 200)).split(b'\0')[0].decode('gbk').replace('\\', '/').lower()
                    objects[ecx]['images'].append(dict(method='button_family',path=name,flags=flags))
                finish((24 if objects[ecx].get('factory') == '0x51d3f0' else 20) if slot == 7 else 12)
            elif slot == 0:
                objects[ecx]['visible'] = words(sp + 4, 1)[0]
                finish(4)
            else:
                raise RuntimeError(f'Unmodelled virtual method {slot}: {hex(address)}')
        elif address < 0x516000 or address > 0x51d700:
            raise RuntimeError(f'Unmodelled external call {address:x}')
        calls.append(address)

    uc.hook_add(UC_HOOK_CODE, hook)
    uc.mem_write(0x71ff000, struct.pack('<3I', 0x300fff0, 0x3007000, 0x3000000))
    uc.mem_write(0x3007000, struct.pack('<4I', 0, 0, 800, 600))
    uc.reg_write(UC_X86_REG_ESP, 0x71ff000)
    uc.reg_write(UC_X86_REG_ECX, 0x3000000)
    try:
        uc.emu_start(entry, 0x300fff1, count=200000)
    except Exception as error:
        raise RuntimeError(f'{error}; pc={uc.reg_read(UC_X86_REG_EIP):x}; last={list(map(hex,calls[-8:]))}') from error
    return [obj for obj in objects.values() if 'rect' in obj]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--image', type=Path, default=ROOT/'build/reports/original-effect-research/pal3-full-runtime.bin')
    ap.add_argument('--output', type=Path, default=ROOT/'build/battle-ui-research/retail-layout.json')
    args = ap.parse_args()
    entries = dict(state=0x516a30, order=0x517650, command=0x519400,
                   ai=0x51b210, lineup=0x51b710, protect=0x51bc70, result=0x51c330)
    layouts = {}
    for name, entry in entries.items():
        print('record', name, flush=True)
        layouts[name] = record(args.image, entry)
    result = dict(image_sha256=hashlib.sha256(args.image.read_bytes()).hexdigest(), layouts=layouts)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
    for name, objects in result['layouts'].items():
        print(name, len(objects), 'rectangles')
        for obj in objects[:10]:
            print(obj['id'], obj['rect'], [i['path'] for i in obj['images']])


if __name__ == '__main__':
    main()
