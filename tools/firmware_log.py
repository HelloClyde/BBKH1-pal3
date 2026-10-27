"""Read this game's diagnostic log from its isolated H1 firmware emulator."""
import argparse
import json
from pathlib import Path
import re
import struct
from firmware_probe import api


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--server', required=True)
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    args = p.parse_args()
    symbols = json.loads(args.build.read_text(encoding='utf-8'))['symbols']
    def words(address, count):
        result = api(args.server, f'/api/debug/memory?address={address}&count={count}')
        values = [int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{8})', result['memory'])]
        if len(values) != count:
            raise ValueError('Incomplete memory read')
        return values
    assert words(symbols['h1pal3_stats'] & 0x1fffffff, 1) == [0x334c4150]
    size = words(symbols['g_log_offset'] & 0x1fffffff, 1)[0]
    assert size <= 251904
    base = symbols['g_log_buffer'] & 0x1fffffff
    result = bytearray()
    for offset in range(0, size, 320):
        count = min(80, (size-offset+3)//4)
        result.extend(struct.pack('<'+'I'*count, *words(base+offset, count)))
    text = result[:size].decode('gbk',errors='replace')
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(text,encoding='utf-8')
    print(json.dumps({'bytes':size,'movie_complete':'MOVIE_VIDEO=COMPLETE' in text,
                      'movie_crc_error':'MOVIE_VIDEO=CRC_ERROR' in text,
                      'script_error':'SCE_VM=ERROR' in text,'output':str(args.output)}))


if __name__ == '__main__':
    main()
