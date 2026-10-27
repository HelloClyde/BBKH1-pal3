"""Convert licensed PAL3 Bink cutscenes into a small streaming format."""

from __future__ import annotations

import hashlib
import shutil
import struct
import subprocess
import zlib
from dataclasses import dataclass
from pathlib import Path

from pack_audio import AUDIO_SAMPLE_RATE


MAGIC_MOVIE = b"P3V\0"
MOVIE_LEGACY_VERSION = 2
MOVIE_VERSION = 3
MOVIE_AVC_VERSION = 4
MOVIE_NATIVE_WIDTH = 480
MOVIE_NATIVE_HEIGHT = 272
MOVIE_WIDTH = 88
MOVIE_HEIGHT = 50
MOVIE_WIDE_WIDTH = 320
MOVIE_WIDE_HEIGHT = 180
MOVIE_FULL_WIDTH = 320
MOVIE_FULL_HEIGHT = 240
MOVIE_FPS = 15
MOVIE_HEADER = struct.Struct("<4sHH4H4I32s")
BINK_HEADER = struct.Struct("<4s4I2I")
FRAME_SIZE = MOVIE_WIDTH * MOVIE_HEIGHT * 2
PIXEL_COUNT = MOVIE_WIDTH * MOVIE_HEIGHT


@dataclass(frozen=True)
class PackedMovie:
    video: bytes
    pcm: bytes
    frame_count: int


def bink_dimensions(source: bytes) -> tuple[int, int]:
    """Read the coded PAL3 Bink dimensions without invoking ffmpeg."""
    if len(source) < BINK_HEADER.size:
        raise ValueError("Bink movie is smaller than its header")
    magic, _size, _frames, _largest, _frames_again, width, height = (
        BINK_HEADER.unpack_from(source)
    )
    if not magic.startswith(b"BIK") or not width or not height:
        raise ValueError("invalid Bink movie header")
    if width > 4096 or height > 4096:
        raise ValueError("Bink movie dimensions are unreasonable")
    return width, height


def movie_dimensions(source: bytes) -> tuple[int, int]:
    """Choose the closest screen-native profile from the source aspect."""
    width, height = bink_dimensions(source)
    wide_error = abs(width * 9 - height * 16)
    full_error = abs(width * 3 - height * 4)
    if wide_error * 3 <= full_error * 9:
        return MOVIE_WIDE_WIDTH, MOVIE_WIDE_HEIGHT
    return MOVIE_FULL_WIDTH, MOVIE_FULL_HEIGHT


def movie_dimensions_supported(width: int, height: int) -> bool:
    return (width, height) in (
        (MOVIE_WIDTH, MOVIE_HEIGHT),
        (MOVIE_WIDE_WIDTH, MOVIE_WIDE_HEIGHT),
        (MOVIE_FULL_WIDTH, MOVIE_FULL_HEIGHT),
        (MOVIE_NATIVE_WIDTH, MOVIE_NATIVE_HEIGHT),
    )


def _frame_size(width: int, height: int) -> int:
    if not movie_dimensions_supported(width, height):
        raise ValueError(f"unsupported movie dimensions {width}x{height}")
    return width * height * 2


def _ffmpeg_path(explicit: Path | None) -> str:
    executable = str(explicit) if explicit else shutil.which("ffmpeg")
    if not executable:
        raise RuntimeError(
            "ffmpeg is required to convert PAL3 movies; install it or "
            "pass --ffmpeg"
        )
    return executable


def _run_ffmpeg(
    source: bytes, arguments: list[str], ffmpeg: Path | None
) -> bytes:
    result = subprocess.run(
        [
            _ffmpeg_path(ffmpeg),
            "-v",
            "error",
            "-threads",
            "2",
            "-filter_threads",
            "2",
            "-i",
            "pipe:0",
            *arguments,
            "pipe:1",
        ],
        input=source,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    if result.returncode != 0:
        detail = result.stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"ffmpeg failed to decode PAL3 movie: {detail}")
    if not result.stdout:
        raise RuntimeError("ffmpeg returned empty PAL3 movie data")
    return result.stdout


def decode_bink_movie(
    source: bytes,
    ffmpeg: Path | None = None,
    *,
    width: int = MOVIE_WIDTH,
    height: int = MOVIE_HEIGHT,
) -> tuple[bytes, bytes]:
    frame_size = _frame_size(width, height)
    video = _run_ffmpeg(
        source,
        [
            "-an",
            "-vf",
            (
                f"fps={MOVIE_FPS},"
                f"scale={width}:{height}:flags=lanczos"
            ),
            "-pix_fmt",
            "rgb565le",
            "-f",
            "rawvideo",
        ],
        ffmpeg,
    )
    if len(video) % frame_size:
        raise RuntimeError("ffmpeg returned an unaligned PAL3 movie frame")
    return video, decode_bink_audio(source, ffmpeg)


def decode_bink_audio(
    source: bytes, ffmpeg: Path | None = None
) -> bytes:
    pcm = _run_ffmpeg(
        source,
        [
            "-vn",
            "-ac",
            "1",
            "-ar",
            str(AUDIO_SAMPLE_RATE),
            "-acodec",
            "pcm_s16le",
            "-f",
            "s16le",
        ],
        ffmpeg,
    )
    if len(pcm) & 1:
        raise RuntimeError("ffmpeg returned unaligned PAL3 movie audio")
    return pcm


def _rgb565_to_rgb332(pixel: int) -> int:
    red = (pixel >> 13) & 0x07
    green = (pixel >> 8) & 0x07
    blue = (pixel >> 3) & 0x03
    return (red << 5) | (green << 2) | blue


def _rgb332_to_rgb565(pixel: int) -> int:
    red = (pixel >> 5) & 0x07
    green = (pixel >> 2) & 0x07
    blue = pixel & 0x03
    red5 = (red << 2) | (red >> 1)
    green6 = (green << 3) | green
    blue5 = (blue << 3) | (blue << 1) | (blue >> 1)
    return (red5 << 11) | (green6 << 5) | blue5


def quantize_frame(
    frame: bytes,
    width: int = MOVIE_WIDTH,
    height: int = MOVIE_HEIGHT,
) -> bytes:
    frame_size = _frame_size(width, height)
    pixel_count = width * height
    if len(frame) != frame_size:
        raise ValueError("movie frame has the wrong dimensions")
    pixels = struct.unpack(f"<{pixel_count}H", frame)
    return bytes(_rgb565_to_rgb332(pixel) for pixel in pixels)


def expand_frame(
    frame: bytes,
    width: int = MOVIE_WIDTH,
    height: int = MOVIE_HEIGHT,
) -> bytes:
    pixel_count = width * height
    if not movie_dimensions_supported(width, height) or (
        len(frame) != pixel_count
    ):
        raise ValueError("indexed movie frame has the wrong dimensions")
    return struct.pack(
        f"<{pixel_count}H",
        *(_rgb332_to_rgb565(pixel) for pixel in frame),
    )


def _encode_indexed_delta(frame: bytes, previous: bytes) -> bytes:
    pixel_count = len(frame)
    if pixel_count == 0 or len(previous) != pixel_count:
        raise ValueError("indexed movie frame has the wrong dimensions")
    result = bytearray()
    index = 0
    while index < pixel_count:
        if frame[index] == previous[index]:
            run = 1
            while (
                run < 128
                and index + run < pixel_count
                and frame[index + run] == previous[index + run]
            ):
                run += 1
            result.append(run - 1)
            index += run
            continue
        repeat = 1
        while (
            repeat < 64
            and index + repeat < pixel_count
            and frame[index + repeat] == frame[index]
        ):
            repeat += 1
        if repeat >= 2:
            result.append(0xC0 | (repeat - 1))
            result.append(frame[index])
            index += repeat
            continue
        literal_start = index
        index += 1
        while index < pixel_count and index - literal_start < 64:
            if frame[index] == previous[index]:
                break
            if (
                index + 1 < pixel_count
                and frame[index + 1] == frame[index]
            ):
                break
            index += 1
        run = index - literal_start
        result.append(0x80 | (run - 1))
        result.extend(frame[literal_start:index])
    return bytes(result)


def encode_delta_frame(
    frame: bytes,
    previous: bytes,
    width: int = MOVIE_WIDTH,
    height: int = MOVIE_HEIGHT,
) -> bytes:
    frame_size = _frame_size(width, height)
    if len(frame) != frame_size or len(previous) != frame_size:
        raise ValueError("movie frame has the wrong dimensions")
    return _encode_indexed_delta(
        quantize_frame(frame, width, height),
        quantize_frame(previous, width, height),
    )


def _decode_indexed_delta(
    encoded: bytes,
    previous: bytes,
    version: int = MOVIE_VERSION,
) -> bytes:
    if not previous:
        raise ValueError("previous indexed frame has the wrong dimensions")
    if version not in (MOVIE_LEGACY_VERSION, MOVIE_VERSION):
        raise ValueError("unsupported movie delta version")
    pixels = bytearray(previous)
    source = 0
    output = 0
    while source < len(encoded) and output < len(pixels):
        control = encoded[source]
        source += 1
        count = (
            (control & 0x3F) + 1
            if version == MOVIE_VERSION and control & 0x80
            else (control & 0x7F) + 1
        )
        if output + count > len(pixels):
            raise ValueError("movie run crosses the frame boundary")
        if version == MOVIE_VERSION and control & 0xC0 == 0xC0:
            if source >= len(encoded):
                raise ValueError("movie repeat run is truncated")
            pixels[output : output + count] = bytes(
                (encoded[source],)
            ) * count
            source += 1
        elif control & 0x80:
            if source + count > len(encoded):
                raise ValueError("movie literal run is truncated")
            pixels[output : output + count] = (
                encoded[source : source + count]
            )
            source += count
        output += count
    if source != len(encoded) or output != len(pixels):
        raise ValueError("movie frame does not decode exactly")
    return bytes(pixels)


def decode_delta_frame(
    encoded: bytes,
    previous: bytes,
    version: int = MOVIE_VERSION,
    width: int = MOVIE_WIDTH,
    height: int = MOVIE_HEIGHT,
) -> bytes:
    frame_size = _frame_size(width, height)
    if len(previous) != frame_size:
        raise ValueError("previous movie frame has the wrong dimensions")
    return expand_frame(
        _decode_indexed_delta(
            encoded,
            quantize_frame(previous, width, height),
            version,
        ),
        width,
        height,
    )


def encode_movie(
    video: bytes,
    source_sha256: bytes,
    width: int = MOVIE_WIDTH,
    height: int = MOVIE_HEIGHT,
) -> bytes:
    if len(source_sha256) != 32:
        raise ValueError("movie source SHA-256 must contain 32 bytes")
    frame_size = _frame_size(width, height)
    pixel_count = width * height
    if not video or len(video) % frame_size:
        raise ValueError("movie video is empty or frame-unaligned")
    previous = bytes(pixel_count)
    payload = bytearray()
    max_frame_size = 0
    frame_count = len(video) // frame_size
    for offset in range(0, len(video), frame_size):
        frame = quantize_frame(
            video[offset : offset + frame_size], width, height
        )
        encoded = _encode_indexed_delta(frame, previous)
        payload.extend(struct.pack("<I", len(encoded)))
        payload.extend(encoded)
        max_frame_size = max(max_frame_size, len(encoded))
        previous = frame
    header = MOVIE_HEADER.pack(
        MAGIC_MOVIE,
        MOVIE_VERSION,
        MOVIE_HEADER.size,
        width,
        height,
        MOVIE_FPS,
        1,
        frame_count,
        max_frame_size,
        zlib.crc32(payload) & 0xFFFFFFFF,
        0,
        source_sha256,
    )
    return header + payload


def transcode_movie(data: bytes) -> bytes:
    """Losslessly migrate a validated v2/v3 indexed stream to current v3."""
    if len(data) < MOVIE_HEADER.size:
        raise ValueError("movie is smaller than its header")
    if MOVIE_HEADER.unpack_from(data)[1]==MOVIE_AVC_VERSION:
        validate_avc_movie(data)
        return data
    (
        magic,
        version,
        header_size,
        width,
        height,
        fps_numerator,
        fps_denominator,
        frame_count,
        _max_frame_size,
        checksum,
        reserved,
        source_sha256,
    ) = MOVIE_HEADER.unpack_from(data)
    if (
        magic != MAGIC_MOVIE
        or version not in (MOVIE_LEGACY_VERSION, MOVIE_VERSION)
        or header_size != MOVIE_HEADER.size
        or not movie_dimensions_supported(width, height)
        or fps_numerator != MOVIE_FPS
        or fps_denominator != 1
        or frame_count == 0
        or reserved != 0
        or zlib.crc32(data[header_size:]) & 0xFFFFFFFF != checksum
    ):
        raise ValueError("movie header or payload is invalid")
    position = header_size
    pixel_count = width * height
    previous = bytes(pixel_count)
    payload = bytearray()
    max_frame_size = 0
    for _ in range(frame_count):
        if position + 4 > len(data):
            raise ValueError("movie frame size is truncated")
        encoded_size = struct.unpack_from("<I", data, position)[0]
        position += 4
        end = position + encoded_size
        if encoded_size == 0 or end > len(data):
            raise ValueError("movie frame payload is truncated")
        frame = _decode_indexed_delta(
            data[position:end], previous, version
        )
        encoded = _encode_indexed_delta(frame, previous)
        payload.extend(struct.pack("<I", len(encoded)))
        payload.extend(encoded)
        max_frame_size = max(max_frame_size, len(encoded))
        previous = frame
        position = end
    if position != len(data):
        raise ValueError("movie has trailing payload")
    header = MOVIE_HEADER.pack(
        MAGIC_MOVIE,
        MOVIE_VERSION,
        MOVIE_HEADER.size,
        width,
        height,
        MOVIE_FPS,
        1,
        frame_count,
        max_frame_size,
        zlib.crc32(payload) & 0xFFFFFFFF,
        0,
        source_sha256,
    )
    return header + payload


def validate_avc_movie(data: bytes) -> None:
    """Validate the native AVC access-unit container without transcoding it."""
    if len(data)<MOVIE_HEADER.size:raise ValueError('AVC header is truncated')
    magic,version,header_size,w,h,fps,den,frames,maximum,crc,reserved,_source=MOVIE_HEADER.unpack_from(data)
    if (magic!=MAGIC_MOVIE or version!=MOVIE_AVC_VERSION or header_size!=64 or
        (w,h)!=(MOVIE_NATIVE_WIDTH,MOVIE_NATIVE_HEIGHT) or fps!=MOVIE_FPS or den!=1 or
        not frames or not maximum or maximum>w*h*2 or reserved or zlib.crc32(data[64:])&0xffffffff!=crc):
        raise ValueError('AVC header or checksum is invalid')
    position=64;seen=0
    for _ in range(frames):
        if position+4>len(data):raise ValueError('AVC frame length is truncated')
        size=struct.unpack_from('<I',data,position)[0];position+=4
        if not size or size>maximum or position+size>len(data) or data[position:position+5]!=b'\x00\x00\x00\x01\x09':
            raise ValueError('AVC access unit is invalid')
        seen=max(seen,size);position+=size
    if position!=len(data) or seen!=maximum:raise ValueError('AVC frame table is invalid')


def pack_bink_movie(
    source: bytes,
    ffmpeg: Path | None = None,
    *,
    width: int = MOVIE_WIDTH,
    height: int = MOVIE_HEIGHT,
) -> PackedMovie:
    frame_size = _frame_size(width, height)
    video, pcm = decode_bink_movie(
        source, ffmpeg, width=width, height=height
    )
    packed = encode_movie(
        video, hashlib.sha256(source).digest(), width, height
    )
    return PackedMovie(
        video=packed,
        pcm=pcm,
        frame_count=len(video) // frame_size,
    )
