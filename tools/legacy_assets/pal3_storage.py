"""Compact on-device storage wrapper for random-access PAL3 packs.

Audio and movie files already use streaming formats and are intentionally
left unwrapped.  P3S/P3A/P3C/P3F/P3I/P3B packs are read as a whole, so a
small LZ4 block wrapper saves NAND space while the device expands directly
into the final pack allocation.
"""

from __future__ import annotations

import struct
from itertools import chain


STORAGE_MAGIC = b"P3Z1"
STORAGE_VERSION = 1
STORAGE_HEADER = struct.Struct("<4s3I")
MIN_MATCH = 4
MAX_OFFSET = 0xFFFF


def _append_length(output: bytearray, length: int) -> None:
    while length >= 255:
        output.append(255)
        length -= 255
    output.append(length)


def compress_lz4_block(data: bytes) -> bytes:
    """Encode the standard LZ4 block sequence grammar deterministically."""
    size = len(data)
    if size == 0:
        return b""
    output = bytearray()
    # Keep several recent offsets for each four-byte prefix.  MIPS code often
    # repeats prologues and load/store sequences more than twice inside the
    # 64 KiB LZ4 window; a two-entry chain hides the longer earlier match and
    # can make a fixed-slot BDA materially larger.
    table: dict[int, tuple[int, ...]] = {}
    anchor = 0
    position = 0

    while position + MIN_MATCH <= size:
        key = struct.unpack_from("<I", data, position)[0]
        references = table.get(key)
        table[key] = (position,) + (
            references[:7] if references is not None else ()
        )
        best_reference = -1
        match_length = 0
        if references is not None:
            for reference in references:
                if (
                    reference < 0
                    or reference >= position
                    or position - reference > MAX_OFFSET
                    or data[
                        reference : reference + MIN_MATCH
                    ] != data[position : position + MIN_MATCH]
                ):
                    continue
                candidate_length = MIN_MATCH
                match_limit = size - position
                while (
                    candidate_length + 8 <= match_limit
                    and data[
                        reference + candidate_length :
                        reference + candidate_length + 8
                    ] == data[
                        position + candidate_length :
                        position + candidate_length + 8
                    ]
                ):
                    candidate_length += 8
                while (
                    candidate_length < match_limit
                    and data[reference + candidate_length] ==
                        data[position + candidate_length]
                ):
                    candidate_length += 1
                if candidate_length > match_length:
                    best_reference = reference
                    match_length = candidate_length
        if best_reference < 0:
            position += 1
            continue

        literal_length = position - anchor
        encoded_match_length = match_length - MIN_MATCH
        token_index = len(output)
        output.append(0)
        output[token_index] = (
            min(literal_length, 15) << 4
        ) | min(encoded_match_length, 15)
        if literal_length >= 15:
            _append_length(output, literal_length - 15)
        output.extend(data[anchor:position])
        output.extend(
            (position - best_reference).to_bytes(2, "little")
        )
        if encoded_match_length >= 15:
            _append_length(output, encoded_match_length - 15)

        match_end = position + match_length
        # Seed the skipped match at a modest stride as well as its final two
        # prefixes.  This retains useful sector-aligned references without
        # turning multi-megabyte pack conversion into an exhaustive search.
        for candidate in chain(
            range(position + 1, match_end, 4),
            (match_end - 2, match_end - 1),
        ):
            if (
                candidate > position
                and candidate + MIN_MATCH <= size
            ):
                candidate_key = struct.unpack_from(
                    "<I", data, candidate
                )[0]
                previous = table.get(candidate_key)
                table[candidate_key] = (candidate,) + (
                    previous[:7] if previous is not None else ()
                )
        position = match_end
        anchor = position

    literal_length = size - anchor
    if literal_length > 0 or not output:
        token_index = len(output)
        output.append(min(literal_length, 15) << 4)
        if literal_length >= 15:
            _append_length(output, literal_length - 15)
        output.extend(data[anchor:])
    return bytes(output)


def decompress_lz4_block(payload: bytes, output_size: int) -> bytes:
    """Reference decoder used by host tests and diagnostics."""
    if output_size < 0:
        raise ValueError("negative PAL3 storage output size")
    output = bytearray()
    position = 0

    def read_length(initial: int) -> int:
        nonlocal position
        value = initial
        if initial != 15:
            return value
        while True:
            if position >= len(payload):
                raise ValueError("truncated PAL3 storage length")
            extra = payload[position]
            position += 1
            value += extra
            if extra != 255:
                return value

    while len(output) < output_size:
        if position >= len(payload):
            raise ValueError("truncated PAL3 storage token")
        token = payload[position]
        position += 1
        literal_length = read_length(token >> 4)
        if (
            literal_length > output_size - len(output)
            or literal_length > len(payload) - position
        ):
            raise ValueError("invalid PAL3 storage literal")
        output.extend(
            payload[position : position + literal_length]
        )
        position += literal_length
        if len(output) == output_size:
            break
        if position + 2 > len(payload):
            raise ValueError("truncated PAL3 storage offset")
        offset = int.from_bytes(
            payload[position : position + 2], "little"
        )
        position += 2
        if offset == 0 or offset > len(output):
            raise ValueError("invalid PAL3 storage offset")
        match_length = read_length(token & 0x0F) + MIN_MATCH
        if match_length > output_size - len(output):
            raise ValueError("invalid PAL3 storage match")
        for _ in range(match_length):
            output.append(output[-offset])
    if len(output) != output_size or position != len(payload):
        raise ValueError("PAL3 storage block has trailing data")
    return bytes(output)


def encode_storage_blob(data: bytes) -> bytes:
    payload = compress_lz4_block(data)
    wrapped_size = STORAGE_HEADER.size + len(payload)
    if wrapped_size >= len(data):
        return data
    return STORAGE_HEADER.pack(
        STORAGE_MAGIC,
        STORAGE_VERSION,
        len(data),
        len(payload),
    ) + payload


def decode_storage_blob(data: bytes) -> bytes:
    if not data.startswith(STORAGE_MAGIC):
        return data
    if len(data) < STORAGE_HEADER.size:
        raise ValueError("truncated PAL3 storage header")
    magic, version, output_size, payload_size = (
        STORAGE_HEADER.unpack_from(data)
    )
    if magic != STORAGE_MAGIC or version != STORAGE_VERSION:
        raise ValueError("unsupported PAL3 storage wrapper")
    if payload_size != len(data) - STORAGE_HEADER.size:
        raise ValueError("invalid PAL3 storage payload size")
    return decompress_lz4_block(
        data[STORAGE_HEADER.size :],
        output_size,
    )
