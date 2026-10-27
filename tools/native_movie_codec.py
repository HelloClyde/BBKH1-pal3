"""Optional native host encoder, checked against the reference before use."""
from __future__ import annotations
import ctypes
import hashlib
import json
from pathlib import Path
import random
import shutil
import struct
import subprocess


def enable(pack_movie, build: Path) -> bool:
    source = Path(__file__).with_suffix('.c')
    compiler = shutil.which('gcc')
    if compiler is None:
        candidate = Path(r'C:\msys64\ucrt64\bin\gcc.exe')
        compiler = str(candidate) if candidate.exists() else None
    if compiler is None:
        return False
    build.mkdir(parents=True, exist_ok=True)
    library = build / 'native_movie_codec.dll'
    if not library.exists() or library.stat().st_mtime < source.stat().st_mtime:
        subprocess.run([compiler, '-shared', '-O3', '-Wall', '-Wextra', '-Werror',
                        '-o', str(library), str(source)], check=True)
    native = ctypes.CDLL(str(library))
    native.pal3_quantize.argtypes = [ctypes.c_char_p, ctypes.c_void_p, ctypes.c_size_t]
    native.pal3_quantize.restype = None
    native.pal3_delta.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_void_p]
    native.pal3_delta.restype = ctypes.c_size_t

    def quantize(frame, width=88, height=50):
        if len(frame) != pack_movie._frame_size(width, height):
            raise ValueError('movie frame has the wrong dimensions')
        output = ctypes.create_string_buffer(width * height)
        native.pal3_quantize(frame, output, width * height)
        return output.raw

    def delta(frame, previous):
        if not frame or len(frame) != len(previous):
            raise ValueError('indexed movie frame has the wrong dimensions')
        output = ctypes.create_string_buffer(len(frame) * 2 + 16)
        used = native.pal3_delta(frame, previous, len(frame), output)
        return output.raw[:used]

    all_pixels = struct.pack('<65536H', *range(65536))
    exhaustive = ctypes.create_string_buffer(65536)
    native.pal3_quantize(all_pixels, exhaustive, 65536)
    if exhaustive.raw != bytes(pack_movie._rgb565_to_rgb332(p) for p in range(65536)):
        raise RuntimeError('Native RGB565 quantization differs from the reference')
    rng = random.Random(0x50335633)
    checked = 0
    for count in (1, 63, 64, 65, 127, 128, 129, 4400, 57600, 76800):
        previous = rng.randbytes(count)
        frames = [previous, bytes(count), bytes([255]) * count, rng.randbytes(count)]
        mixed = bytearray(previous)
        for i in range(0, count, 91):
            mixed[i:i + 37] = bytes([i & 255]) * min(37, count - i)
        frames.append(bytes(mixed))
        for frame in frames:
            if delta(frame, previous) != pack_movie._encode_indexed_delta(frame, previous):
                raise RuntimeError('Native movie delta encoding differs from the reference')
            checked += 1
    pack_movie.quantize_frame = quantize
    pack_movie._encode_indexed_delta = delta
    (build / 'native-movie-codec-validation.json').write_text(json.dumps({
        'quantization_exhaustive_pixels': 65536, 'delta_comparison_cases': checked,
        'reference_match': True, 'source_sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
    }, indent=2) + '\n', encoding='utf-8')
    print('Native movie codec: all 65536 RGB565 values and 50 delta fixtures match the reference', flush=True)
    return True
