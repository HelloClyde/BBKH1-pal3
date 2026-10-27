#!/usr/bin/env python3
"""Bundle generated random-access packs to avoid FAT16 cluster waste."""

from __future__ import annotations

import argparse
import hashlib
import struct
from dataclasses import dataclass
from pathlib import Path


BUNDLE_MAGIC = b"P3R1"
BUNDLE_VERSION = 1
BUNDLE_HEADER = struct.Struct("<4s5I")
BUNDLE_RECORD = struct.Struct("<3I")
BUNDLE_NAME = "PAL3.PAK"
BUNDLE_LIST_NAME = "PAL3.PAK.LST"
PACK_SUFFIXES = frozenset(
    {".p3s", ".p3a", ".p3b", ".p3c", ".p3f", ".p3i"}
)


@dataclass(frozen=True)
class BundleMember:
    relative_path: str
    path_hash: int
    offset: int
    size: int
    sha256: str


def align4(value: int) -> int:
    return (value + 3) & ~3


def bundle_path_hash(relative_path: str) -> int:
    normalized = relative_path.replace("\\", "/").strip("/").lower()
    value = 2166136261
    for byte in normalized.encode("utf-8"):
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


def build_asset_bundle(root: Path, *, expand_storage: bool = False,
                       storage_policy: bytes | None = None) -> tuple[bytes, tuple[BundleMember, ...]]:
    if expand_storage and storage_policy is not None:
        raise ValueError('Choose full expansion or a previous bundle storage policy')
    expanded_paths = set()
    if storage_policy is not None:
        expanded_paths = {key for key, offset, size in parse_asset_bundle(storage_policy)
                          if storage_policy[offset:offset + 4] != b'P3Z1'}
    paths = sorted(
        (
            path
            for path in root.rglob("*")
            if path.is_file()
            and path.suffix.casefold() in PACK_SUFFIXES
            and path.name.casefold() != "manifest.p3m"
        ),
        key=lambda path: path.relative_to(root).as_posix().casefold(),
    )
    if not paths:
        raise ValueError(f"no random-access PAL3 packs below {root}")
    sources: list[tuple[str, int, bytes, str]] = []
    hashes: dict[int, str] = {}
    for path in paths:
        relative = path.relative_to(root).as_posix()
        path_hash = bundle_path_hash(relative)
        if path_hash == 0:
            raise ValueError(f"PAL3 bundle path hash is reserved: {relative}")
        collision = hashes.get(path_hash)
        if collision is not None:
            raise ValueError(
                f"PAL3 bundle path hash collision: {collision}, {relative}"
            )
        hashes[path_hash] = relative
        data = path.read_bytes()
        if expand_storage or path_hash in expanded_paths:
            # H1 streams from one PAK; keep the previous H1 release's policy
            # of expanding loose P3Z wrappers at build time, not during play.
            from pal3_storage import decode_storage_blob
            data = decode_storage_blob(data)
        sources.append((
            relative,
            path_hash,
            data,
            hashlib.sha256(data).hexdigest(),
        ))
    sources.sort(key=lambda row: row[1])
    index_offset = BUNDLE_HEADER.size
    data_offset = align4(
        index_offset + len(sources) * BUNDLE_RECORD.size
    )
    records = bytearray()
    payload = bytearray(data_offset)
    members: list[BundleMember] = []
    cursor = data_offset
    for relative, path_hash, data, digest in sources:
        cursor = align4(cursor)
        if len(payload) < cursor:
            payload.extend(bytes(cursor - len(payload)))
        records.extend(BUNDLE_RECORD.pack(path_hash, cursor, len(data)))
        payload.extend(data)
        members.append(BundleMember(
            relative, path_hash, cursor, len(data), digest
        ))
        cursor += len(data)
    file_size = len(payload)
    payload[:BUNDLE_HEADER.size] = BUNDLE_HEADER.pack(
        BUNDLE_MAGIC,
        BUNDLE_VERSION,
        len(members),
        index_offset,
        data_offset,
        file_size,
    )
    payload[index_offset:index_offset + len(records)] = records
    parse_asset_bundle(bytes(payload))
    return bytes(payload), tuple(members)


def parse_asset_bundle(data: bytes) -> tuple[tuple[int, int, int], ...]:
    if len(data) < BUNDLE_HEADER.size:
        raise ValueError("PAL3 bundle is smaller than its header")
    magic, version, count, index_offset, data_offset, file_size = (
        BUNDLE_HEADER.unpack_from(data)
    )
    expected_data_offset = align4(
        BUNDLE_HEADER.size + count * BUNDLE_RECORD.size
    )
    if (
        magic != BUNDLE_MAGIC
        or version != BUNDLE_VERSION
        or count == 0
        or index_offset != BUNDLE_HEADER.size
        or data_offset != expected_data_offset
        or file_size != len(data)
    ):
        raise ValueError("PAL3 bundle header is invalid")
    records: list[tuple[int, int, int]] = []
    previous_hash = -1
    previous_end = data_offset
    for index in range(count):
        record = BUNDLE_RECORD.unpack_from(
            data, index_offset + index * BUNDLE_RECORD.size
        )
        path_hash, offset, size = record
        if (
            path_hash <= previous_hash
            or size == 0
            or offset < data_offset
            or offset & 3
            or offset < previous_end
            or size > file_size - offset
        ):
            raise ValueError("PAL3 bundle record is invalid")
        records.append(record)
        previous_hash = path_hash
        previous_end = offset + size
    return tuple(records)


def write_asset_bundle(root: Path, *, expand_storage: bool = False,
                       storage_policy: bytes | None = None) -> tuple[int, int]:
    data, members = build_asset_bundle(root, expand_storage=expand_storage,
                                      storage_policy=storage_policy)
    bundle_path = root / BUNDLE_NAME
    list_path = root / BUNDLE_LIST_NAME
    list_data = "".join(
        f"{member.relative_path}\t{member.size}\t{member.sha256}\n"
        for member in sorted(members, key=lambda row: row.relative_path)
    ).encode("utf-8")
    for path, payload in ((bundle_path, data), (list_path, list_data)):
        temporary = path.with_name(path.name + ".tmp")
        temporary.write_bytes(payload)
        temporary.replace(path)
    return len(data), len(members)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--expand-storage", action="store_true",
                        help="Expand loose P3Z wrappers before bundling for H1 load speed")
    parser.add_argument("--storage-policy", type=Path,
                        help="Preserve the per-member expansion policy of a prior deployed PAK")
    args = parser.parse_args()
    root = args.root.resolve()
    if not root.is_dir():
        raise SystemExit(f"PAL3 asset root not found: {root}")
    size, count = write_asset_bundle(root, expand_storage=args.expand_storage,
                                    storage_policy=args.storage_policy.read_bytes() if args.storage_policy else None)
    print(
        f"PAL3 random-access bundle: files={count}, bytes={size}, "
        f"output={root / BUNDLE_NAME}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
