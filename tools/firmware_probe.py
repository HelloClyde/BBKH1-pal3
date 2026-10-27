"""Capture read-only evidence from this port running under full H1 firmware."""
from pathlib import Path
import argparse
import json
import re
import struct
import sys
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / 'vendor/h1-sdk/scripts'))
from navigate_emulator_game_slot import capture, api

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server', required=True)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--label', required=True)
    args = parser.parse_args()
    meta = json.loads(args.build.read_text(encoding='utf-8'))
    address = meta['symbols']['h1pal3_stats'] & 0x1fffffff
    result = api(args.server, f'/api/debug/memory?address={address}&count=13')
    values = [int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{8})', result['memory'])]
    if len(values) != 13 or values[0] != 0x334c4150:
        raise ValueError('Loaded BDA does not match the supplied symbol metadata')
    names = 'magic version frames keys taps io_reads io_bytes error allocated_bytes peak_allocated_bytes presents_skipped audio_batches audio_underruns'.split()
    args.output.mkdir(parents=True, exist_ok=True)
    screenshot = args.output / (args.label + '.png')
    capture(args.server, screenshot)
    evidence = {'kind': 'Full H1 V1.41 firmware under QEMU; not physical hardware',
                'bda_sha256': meta['sha256'], 'label': args.label,
                'stats': dict(zip(names, values)), 'status': api(args.server, '/api/status'),
                'screenshot': str(screenshot.resolve()), 'device_modified': False}
    (args.output / (args.label + '.json')).write_text(json.dumps(evidence, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(evidence['stats'], indent=2))

if __name__ == '__main__':
    main()
