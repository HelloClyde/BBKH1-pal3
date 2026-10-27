"""Pack the PAL3 target image for the fixed-slot bootstrap loader."""

from __future__ import annotations

import argparse
import struct
from pathlib import Path

from pal3_storage import compress_lz4_block, decompress_lz4_block


EXECUTABLE_MAGIC = b"P3L1"
EXECUTABLE_VERSION = 1
EXECUTABLE_TARGET_ADDRESS = 0x81C40000
EXECUTABLE_MAX_OUTPUT_SIZE = 512 * 1024
EXECUTABLE_HEADER = struct.Struct("<4s4I")


def encode_executable(
    image: bytes,
    *,
    target_address: int = EXECUTABLE_TARGET_ADDRESS,
) -> bytes:
    if not image:
        raise ValueError("PAL3 executable image is empty")
    if len(image) > EXECUTABLE_MAX_OUTPUT_SIZE:
        raise ValueError("PAL3 executable image exceeds bootstrap limit")
    if target_address & 3:
        raise ValueError("PAL3 executable target must be 4-byte aligned")
    if not 0x80000000 <= target_address < 0xA0000000:
        raise ValueError("PAL3 executable target is not a cached KSEG0 address")
    if target_address + len(image) > 0xA0000000:
        raise ValueError("PAL3 executable image crosses the KSEG0 boundary")
    payload = compress_lz4_block(image)
    return EXECUTABLE_HEADER.pack(
        EXECUTABLE_MAGIC,
        EXECUTABLE_VERSION,
        target_address,
        len(image),
        len(payload),
    ) + payload


def decode_executable(data: bytes) -> tuple[int, bytes]:
    if len(data) < EXECUTABLE_HEADER.size:
        raise ValueError("truncated PAL3 executable header")
    magic, version, target_address, output_size, payload_size = (
        EXECUTABLE_HEADER.unpack_from(data)
    )
    if magic != EXECUTABLE_MAGIC or version != EXECUTABLE_VERSION:
        raise ValueError("unsupported PAL3 executable wrapper")
    if output_size == 0 or output_size > EXECUTABLE_MAX_OUTPUT_SIZE:
        raise ValueError("invalid PAL3 executable output size")
    if target_address & 3 or not 0x80000000 <= target_address < 0xA0000000:
        raise ValueError("invalid PAL3 executable target address")
    if target_address + output_size > 0xA0000000:
        raise ValueError("PAL3 executable output crosses KSEG0")
    if payload_size != len(data) - EXECUTABLE_HEADER.size:
        raise ValueError("invalid PAL3 executable payload size")
    image = decompress_lz4_block(
        data[EXECUTABLE_HEADER.size :], output_size
    )
    return target_address, image


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument(
        "--target-address",
        type=lambda value: int(value, 0),
        default=EXECUTABLE_TARGET_ADDRESS,
    )
    arguments = parser.parse_args()
    image = arguments.input.read_bytes()
    wrapped = encode_executable(
        image, target_address=arguments.target_address
    )
    target, decoded = decode_executable(wrapped)
    if decoded != image:
        raise RuntimeError("PAL3 executable verification failed")
    arguments.output.parent.mkdir(parents=True, exist_ok=True)
    temporary = arguments.output.with_suffix(arguments.output.suffix + ".tmp")
    temporary.write_bytes(wrapped)
    temporary.replace(arguments.output)
    print(f"input_size={len(image)}")
    print(f"payload_size={len(wrapped) - EXECUTABLE_HEADER.size}")
    print(f"wrapped_size={len(wrapped)}")
    print(f"target_address=0x{target:08x}")


if __name__ == "__main__":
    main()
