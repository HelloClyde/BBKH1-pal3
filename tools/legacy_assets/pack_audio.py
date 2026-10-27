"""Convert licensed PAL3 audio into streamable BBK 9588 PCM files."""

from __future__ import annotations

import array
import shutil
import struct
import subprocess
import sys
import wave
import zlib
from pathlib import Path


MAGIC_AUDIO = b"P3W\0"
AUDIO_VERSION = 2
AUDIO_SOURCE_SAMPLE_RATE = 22050
AUDIO_SAMPLE_RATE = 11025
AUDIO_BITS_PER_SAMPLE = 4
AUDIO_CHANNELS = 1
AUDIO_HEADER = struct.Struct("<4sHHIHH4I")

IMA_INDEX_TABLE = (-1, -1, -1, -1, 2, 4, 6, 8)
IMA_STEP_TABLE = (
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28,
    31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
    118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337,
    371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060,
    1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749,
    3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132,
    7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
    18500, 20350, 22385, 24623, 27086, 29794, 32767,
)


def encode_ima_adpcm(pcm: bytes) -> bytes:
    """Encode signed 16-bit mono PCM as a continuous IMA ADPCM nibble stream."""
    if len(pcm) & 1:
        raise ValueError("PCM byte count must be aligned to 16-bit samples")
    samples = array.array("h")
    samples.frombytes(pcm)
    if sys.byteorder != "little":
        samples.byteswap()
    predictor = 0
    step_index = 0
    packed = bytearray()
    pending = 0
    low_nibble = True
    for target in samples:
        step = IMA_STEP_TABLE[step_index]
        difference = int(target) - predictor
        code = 0
        if difference < 0:
            code = 8
            difference = -difference
        reconstructed = step >> 3
        if difference >= step:
            code |= 4
            difference -= step
            reconstructed += step
        if difference >= (step >> 1):
            code |= 2
            difference -= step >> 1
            reconstructed += step >> 1
        if difference >= (step >> 2):
            code |= 1
            reconstructed += step >> 2
        if code & 8:
            predictor -= reconstructed
        else:
            predictor += reconstructed
        predictor = max(-32768, min(32767, predictor))
        step_index += IMA_INDEX_TABLE[code & 7]
        step_index = max(0, min(88, step_index))
        if low_nibble:
            pending = code & 0x0F
            low_nibble = False
        else:
            packed.append(pending | ((code & 0x0F) << 4))
            low_nibble = True
    if not low_nibble:
        packed.append(pending)
    return bytes(packed)


def decode_ima_adpcm(data: bytes, sample_count: int) -> bytes:
    """Reference decoder used by tests and format validation."""
    if sample_count < 0 or len(data) != (sample_count + 1) // 2:
        raise ValueError("IMA ADPCM data length does not match sample count")
    predictor = 0
    step_index = 0
    samples = array.array("h")
    for index in range(sample_count):
        packed = data[index >> 1]
        code = (packed >> (4 if index & 1 else 0)) & 0x0F
        step = IMA_STEP_TABLE[step_index]
        difference = step >> 3
        if code & 4:
            difference += step
        if code & 2:
            difference += step >> 1
        if code & 1:
            difference += step >> 2
        if code & 8:
            predictor -= difference
        else:
            predictor += difference
        predictor = max(-32768, min(32767, predictor))
        step_index += IMA_INDEX_TABLE[code & 7]
        step_index = max(0, min(88, step_index))
        samples.append(predictor)
    if sys.byteorder != "little":
        samples.byteswap()
    return samples.tobytes()


def encode_audio_pcm(pcm: bytes, *, loop: bool = False) -> bytes:
    if len(pcm) & 1:
        raise ValueError("PCM byte count must be aligned to 16-bit samples")
    compressed = encode_ima_adpcm(pcm)
    flags = 1 if loop else 0
    return AUDIO_HEADER.pack(
        MAGIC_AUDIO,
        AUDIO_VERSION,
        AUDIO_HEADER.size,
        AUDIO_SAMPLE_RATE,
        AUDIO_BITS_PER_SAMPLE,
        AUDIO_CHANNELS,
        len(pcm) // 2,
        zlib.crc32(compressed) & 0xFFFFFFFF,
        flags,
        0,
    ) + compressed


def decode_wave_pcm(path: Path) -> bytes:
    with wave.open(str(path), "rb") as source:
        channels = source.getnchannels()
        sample_width = source.getsampwidth()
        sample_rate = source.getframerate()
        compression = source.getcomptype()
        frame_count = source.getnframes()
        frames = source.readframes(frame_count)
    rate_ratio = (
        sample_rate // AUDIO_SAMPLE_RATE
        if sample_rate % AUDIO_SAMPLE_RATE == 0 else 0
    )
    if (
        channels not in (1, 2)
        or sample_width != 2
        or rate_ratio not in (1, 2, 4)
        or compression != "NONE"
    ):
        raise ValueError(
            f"unsupported WAV format in {path}: "
            f"{channels}ch/{sample_width * 8}bit/{sample_rate}Hz/"
            f"{compression}"
        )
    samples = array.array("h")
    samples.frombytes(frames)
    if sys.byteorder != "little":
        samples.byteswap()
    if channels == 2:
        mono = array.array(
            "h",
            (
                (int(samples[index]) + int(samples[index + 1])) // 2
                for index in range(0, len(samples), 2)
            ),
        )
        samples = mono
    if rate_ratio > 1:
        samples = array.array(
            "h",
            (
                (
                    sum(
                        int(value)
                        for value in samples[index : index + rate_ratio]
                    )
                    + int(samples[-1]) * max(
                        0, index + rate_ratio - len(samples)
                    )
                ) // rate_ratio
                for index in range(0, len(samples), rate_ratio)
            ),
        )
    if sys.byteorder != "little":
        samples.byteswap()
    return samples.tobytes()


def decode_mp3_pcm(data: bytes, ffmpeg: Path | None = None) -> bytes:
    executable = str(ffmpeg) if ffmpeg else shutil.which("ffmpeg")
    if not executable:
        raise RuntimeError(
            "ffmpeg is required to convert PAL3 music; install it or "
            "make ffmpeg available on PATH"
        )
    result = subprocess.run(
        [
            executable,
            "-v",
            "error",
            "-threads",
            "2",
            "-filter_threads",
            "2",
            "-f",
            "mp3",
            "-i",
            "pipe:0",
            "-f",
            "s16le",
            "-acodec",
            "pcm_s16le",
            "-ar",
            str(AUDIO_SAMPLE_RATE),
            "-ac",
            str(AUDIO_CHANNELS),
            "pipe:1",
        ],
        input=data,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    if result.returncode != 0:
        detail = result.stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"ffmpeg failed to decode PAL3 music: {detail}")
    if not result.stdout or len(result.stdout) & 1:
        raise RuntimeError("ffmpeg returned empty or unaligned PCM")
    return result.stdout

