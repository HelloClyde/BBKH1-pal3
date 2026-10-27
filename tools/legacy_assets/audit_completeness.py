#!/usr/bin/env python3
"""Build one deterministic PAL3 format/opcode/resource gap report."""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
import zlib
from dataclasses import asdict, dataclass
from pathlib import Path, PurePosixPath

from build_assets import (
    ENTRY_ACTOR,
    ENTRY_AUDIO,
    ENTRY_COMBAT,
    ENTRY_FONT,
    ENTRY_IMAGE,
    ENTRY_MOVIE,
    ENTRY_SCENE,
    ENTRY_SCRIPT,
    decode_manifest_file_entries,
)
from pack_asset_bundle import (
    BUNDLE_LIST_NAME,
    BUNDLE_NAME,
    bundle_path_hash,
    parse_asset_bundle,
)
from pack_audio import (
    AUDIO_BITS_PER_SAMPLE,
    AUDIO_CHANNELS,
    AUDIO_HEADER,
    AUDIO_SAMPLE_RATE,
    AUDIO_VERSION,
    MAGIC_AUDIO,
)
from pack_movie import (
    MAGIC_MOVIE,
    MOVIE_FPS,
    MOVIE_HEADER,
    MOVIE_LEGACY_VERSION,
    MOVIE_VERSION,
    MOVIE_AVC_VERSION,
    validate_avc_movie,
    movie_dimensions_supported,
)
from pal3_pack import (
    MAGIC_ACTOR,
    MAGIC_COMBAT,
    MAGIC_FONT,
    MAGIC_IMAGE,
    MAGIC_SCRIPT,
    MAGIC_SCENE,
    parse_pack,
)
from pal3_storage import decode_storage_blob


SCHEMA_VERSION = 1
DEFAULT_JSON_NAME = "pal3-missing-report.json"
DEFAULT_TEXT_NAME = "pal3-missing-report.txt"
RANDOM_ACCESS_KINDS = frozenset({
    ENTRY_SCENE,
    ENTRY_ACTOR,
    ENTRY_SCRIPT,
    ENTRY_FONT,
    ENTRY_IMAGE,
    ENTRY_COMBAT,
})
KIND_FORMATS = {
    ENTRY_SCENE: ("scene", ".p3s", MAGIC_SCENE),
    ENTRY_ACTOR: ("actor", ".p3a", MAGIC_ACTOR),
    ENTRY_SCRIPT: ("script", ".p3c", MAGIC_SCRIPT),
    ENTRY_FONT: ("font", ".p3f", MAGIC_FONT),
    ENTRY_AUDIO: ("audio", ".p3w", MAGIC_AUDIO),
    ENTRY_IMAGE: ("image", ".p3i", MAGIC_IMAGE),
    ENTRY_COMBAT: ("combat", ".p3b", MAGIC_COMBAT),
    ENTRY_MOVIE: ("movie", ".p3v", MAGIC_MOVIE),
}
GENERATED_SUFFIXES = frozenset(
    {value[1] for value in KIND_FORMATS.values()} | {".p3m", ".p3t"}
)
ISSUE_ACTOR_STATUSES = frozenset({
    "UNAVAILABLE",
    "MISSING",
    "MISSING-PACK",
    "FORM-ALTERNATE-SKIPPED",
    "RETAIL-NOOP-SKIPPED",
    "AMBIGUOUS-SKIPPED",
    "OPTIONAL-SKIPPED",
})


@dataclass(frozen=True, order=True)
class Issue:
    category: str
    source: str
    reference: str
    detail: str


def _safe_relative_path(value: str) -> str:
    pure = PurePosixPath(value.replace("\\", "/"))
    if (
        pure.is_absolute()
        or not pure.parts
        or any(part in ("", ".", "..") for part in pure.parts)
    ):
        raise ValueError(f"unsafe relative path: {value!r}")
    return pure.as_posix()


def _hex_digest(value: object) -> bool:
    if not isinstance(value, str) or len(value) != 64:
        return False
    try:
        bytes.fromhex(value)
    except ValueError:
        return False
    return True


def _validate_audio(data: bytes) -> None:
    if len(data) < AUDIO_HEADER.size:
        raise ValueError("audio is smaller than its header")
    (
        magic,
        version,
        header_size,
        sample_rate,
        bits_per_sample,
        channels,
        sample_count,
        checksum,
        flags,
        reserved,
    ) = AUDIO_HEADER.unpack_from(data)
    payload = data[header_size:]
    if (
        magic != MAGIC_AUDIO
        or version != AUDIO_VERSION
        or header_size != AUDIO_HEADER.size
        or sample_rate != AUDIO_SAMPLE_RATE
        or bits_per_sample != AUDIO_BITS_PER_SAMPLE
        or channels != AUDIO_CHANNELS
        or sample_count == 0
        or len(payload) != (sample_count + 1) // 2
        or zlib.crc32(payload) & 0xFFFFFFFF != checksum
        or flags & ~1
        or reserved != 0
    ):
        raise ValueError("audio header or payload is invalid")


def _validate_movie(data: bytes) -> None:
    if len(data) < MOVIE_HEADER.size:
        raise ValueError("movie is smaller than its header")
    if MOVIE_HEADER.unpack_from(data)[1]==MOVIE_AVC_VERSION:
        validate_avc_movie(data)
        return
    (
        magic,
        version,
        header_size,
        width,
        height,
        fps_numerator,
        fps_denominator,
        frame_count,
        max_frame_size,
        checksum,
        reserved,
        _source_sha256,
    ) = MOVIE_HEADER.unpack_from(data)
    payload = data[header_size:]
    if (
        magic != MAGIC_MOVIE
        or version not in (MOVIE_LEGACY_VERSION, MOVIE_VERSION)
        or header_size != MOVIE_HEADER.size
        or not movie_dimensions_supported(width, height)
        or fps_numerator != MOVIE_FPS
        or fps_denominator != 1
        or frame_count == 0
        or max_frame_size == 0
        or zlib.crc32(payload) & 0xFFFFFFFF != checksum
        or reserved != 0
    ):
        raise ValueError("movie header or payload is invalid")
    position = 0
    observed_maximum = 0
    for _ in range(frame_count):
        if position + 4 > len(payload):
            raise ValueError("movie frame size is truncated")
        frame_size = struct.unpack_from("<I", payload, position)[0]
        position += 4
        if (
            frame_size == 0
            or frame_size > max_frame_size
            or frame_size > len(payload) - position
        ):
            raise ValueError("movie frame payload is invalid")
        observed_maximum = max(observed_maximum, frame_size)
        position += frame_size
    if position != len(payload) or observed_maximum != max_frame_size:
        raise ValueError("movie frame table or maximum size is invalid")


def _validate_asset_format(kind: int, logical: bytes) -> None:
    if kind in RANDOM_ACCESS_KINDS:
        parse_pack(logical, KIND_FORMATS[kind][2])
    elif kind == ENTRY_AUDIO:
        _validate_audio(logical)
    elif kind == ENTRY_MOVIE:
        _validate_movie(logical)
    else:
        raise ValueError(f"unknown manifest kind {kind}")


def _read_manifest(
    asset_root: Path,
) -> tuple[dict[str, tuple[int, int, bytes]], list[Issue]]:
    issues: list[Issue] = []
    path = asset_root / "manifest.p3m"
    try:
        entries = decode_manifest_file_entries(path.read_bytes())
    except (OSError, ValueError) as error:
        issues.append(Issue(
            "manifest",
            "manifest.p3m",
            "manifest",
            str(error),
        ))
        return {}, issues
    folded: dict[str, str] = {}
    for relative_path in sorted(entries):
        collision = folded.get(relative_path.casefold())
        if (
            collision is not None
            and entries[collision] != entries[relative_path]
        ):
            issues.append(Issue(
                "manifest_case_collision",
                "manifest.p3m",
                relative_path,
                f"case alias metadata differs from {collision}",
            ))
        folded[relative_path.casefold()] = relative_path
    return entries, issues


def _audit_manifest_files(
    asset_root: Path,
    entries: dict[str, tuple[int, int, bytes]],
) -> tuple[list[Issue], dict[str, tuple[int, bytes]]]:
    issues: list[Issue] = []
    physical: dict[str, tuple[int, bytes]] = {}
    for relative_path, (kind, expected_size, expected_digest) in sorted(
        entries.items()
    ):
        format_info = KIND_FORMATS.get(kind)
        if format_info is None:
            issues.append(Issue(
                "unknown_asset_kind",
                "manifest.p3m",
                relative_path,
                f"kind={kind}",
            ))
            continue
        if PurePosixPath(relative_path).suffix.casefold() != format_info[1]:
            issues.append(Issue(
                "kind_suffix_mismatch",
                "manifest.p3m",
                relative_path,
                f"kind={format_info[0]} expects {format_info[1]}",
            ))
        target = asset_root.joinpath(*PurePosixPath(relative_path).parts)
        try:
            stored = target.read_bytes()
        except OSError as error:
            issues.append(Issue(
                "missing_file",
                "manifest.p3m",
                relative_path,
                str(error),
            ))
            continue
        physical[relative_path] = (
            len(stored), hashlib.sha256(stored).digest()
        )
        try:
            logical = decode_storage_blob(stored)
        except ValueError as error:
            issues.append(Issue(
                "storage_format",
                relative_path,
                relative_path,
                str(error),
            ))
            continue
        if len(logical) != expected_size:
            issues.append(Issue(
                "size_mismatch",
                "manifest.p3m",
                relative_path,
                f"expected={expected_size} actual={len(logical)}",
            ))
        digest = hashlib.sha256(logical).digest()
        if digest != expected_digest:
            issues.append(Issue(
                "sha256_mismatch",
                "manifest.p3m",
                relative_path,
                f"expected={expected_digest.hex()} actual={digest.hex()}",
            ))
        try:
            _validate_asset_format(kind, logical)
        except ValueError as error:
            issues.append(Issue(
                "asset_format",
                relative_path,
                format_info[0],
                str(error),
            ))
    manifest_paths = {path.casefold() for path in entries}
    for candidate in sorted(
        path for path in asset_root.rglob("*")
        if path.is_file() and path.suffix.casefold() in GENERATED_SUFFIXES
    ):
        relative = candidate.relative_to(asset_root).as_posix()
        if relative.casefold() == "manifest.p3m":
            continue
        if relative.casefold() not in manifest_paths:
            issues.append(Issue(
                "unmanifested_asset",
                relative,
                relative,
                "generated asset is not referenced by manifest.p3m",
            ))
    return issues, physical


PERFORMANCE_INDEX = 0x70011
PERFORMANCE_INFO = 0x70012
PERFORMANCE_MAX_BYTES = 64 * 1024 * 1024


def _read_performance_references(asset_root: Path, entries):
    """Expand only explicit references from the one canonical combat pack.

    Auxiliary files are not manifest COMBAT entries: runtime's single primary
    combat invariant remains intact. No filename glob acts as a whitelist.
    """
    auxiliary, issues = {}, []
    combat_paths = [path for path, (kind, _, _) in entries.items()
                    if kind == ENTRY_COMBAT]
    if not combat_paths:
        return auxiliary, issues
    source = 'combat/PAL3.p3b'
    try:
        if len(combat_paths) != 1 or combat_paths[0].casefold() != source.casefold():
            raise ValueError('expected exactly one canonical combat/PAL3.p3b manifest entry')
        source = combat_paths[0]
        raw = decode_storage_blob((asset_root / source).read_bytes())
        _, size, digest = entries[source]
        if (len(raw), hashlib.sha256(raw).digest()) != (size, digest):
            raise ValueError('primary combat does not match manifest logical metadata')
        main = parse_pack(raw, MAGIC_COMBAT)
        indices = [s for s in main.sections if s.type == PERFORMANCE_INDEX]
        if not indices:
            return auxiliary, issues  # Older packs have no auxiliary references.
        index = main.section(PERFORMANCE_INDEX)
        if index.flags or index.stride != 16 or index.count != 10 or index.size != 160:
            raise ValueError('performance index must contain exactly ten 16-byte records')
        rows = list(struct.iter_unpack('<4I', index.data))
        if {row[0] for row in rows} != set(range(501, 511)):
            raise ValueError('performance index must reference each combo 501..510 exactly once')
        for combo, frames, peak, byte_count in rows:
            if not (1 <= frames <= 3600 and 1 <= peak <= 8192 and
                    64 + 7 * 24 + 32 <= byte_count <= PERFORMANCE_MAX_BYTES):
                raise ValueError(f'invalid performance index limits for {combo}')
    except (OSError, ValueError) as error:
        issues.append(Issue('performance_index', source, source, str(error)))
        return auxiliary, issues
    for combo, frames, peak, byte_count in rows:
        relative = f'combat/perf{combo}.p3b'
        try:
            path = asset_root / relative
            if path.stat().st_size != byte_count:
                raise ValueError('auxiliary file size differs from the primary index')
            data = path.read_bytes()
            if not data.startswith(MAGIC_COMBAT):
                raise ValueError('streamed auxiliary pack must be raw P3B, not an outer storage wrapper')
            pack = parse_pack(data, MAGIC_COMBAT)
            if pack.flags or [s.type for s in pack.sections] != list(range(0x70012, 0x70019)):
                raise ValueError('auxiliary pack must have the seven ordered performance sections')
            if any(s.flags for s in pack.sections):
                raise ValueError('auxiliary section flags are reserved')
            info_section = pack.section(PERFORMANCE_INFO)
            if (info_section.count, info_section.stride, info_section.size) != (1, 32, 32):
                raise ValueError('invalid performance info layout')
            info = struct.unpack('<8I', info_section.data)
            if info[:4] != (combo, 30, frames, peak) or not 1 <= info[4] <= 256 or info[5:7] != (64, 1):
                raise ValueError('performance info does not match its index/fps/geometry format')
            table, geometry, textures, pixels, alpha, sounds = pack.sections[1:]
            for section, stride, limit in ((table,16,3600*16), (geometry,1,PERFORMANCE_MAX_BYTES),
                    (textures,24,256*24), (pixels,2,8*1024*1024),
                    (alpha,1,4*1024*1024), (sounds,16,4096*16)):
                if section.stride != stride or section.count*stride != section.size or section.size > limit:
                    raise ValueError('invalid performance section dimensions')
            if table.count != frames or textures.count != info[4]:
                raise ValueError('performance frame/texture table count differs from info')
            checksum = 0
            for section in (table, textures, pixels, alpha, sounds):
                checksum = zlib.crc32(section.data, checksum)
            if checksum & 0xffffffff != info[7]:
                raise ValueError('performance metadata CRC mismatch')
            for offset, length, count, checksum in struct.iter_unpack('<4I', table.data):
                if count > peak or offset > geometry.size or length > geometry.size-offset or length > 1024*1024 or (not count and (length or checksum)):
                    raise ValueError('performance frame points outside geometry or exceeds its peak')
            auxiliary[relative] = (ENTRY_COMBAT, len(data), hashlib.sha256(data).digest())
        except (OSError, ValueError) as error:
            issues.append(Issue('performance_auxiliary', source, relative, str(error)))
    return auxiliary, issues


def _parse_bundle_list(data: bytes) -> dict[str, tuple[int, bytes]]:
    result: dict[str, tuple[int, bytes]] = {}
    folded: set[str] = set()
    text = data.decode("utf-8")
    for line_number, line in enumerate(text.splitlines(), start=1):
        fields = line.split("\t")
        if len(fields) != 3:
            raise ValueError(f"bundle list line {line_number} is invalid")
        relative = _safe_relative_path(fields[0])
        if relative in result or relative.casefold() in folded:
            raise ValueError(f"duplicate bundle list path: {relative}")
        try:
            size = int(fields[1], 10)
            digest = bytes.fromhex(fields[2])
        except ValueError as error:
            raise ValueError(
                f"bundle list line {line_number} metadata is invalid"
            ) from error
        if size <= 0 or len(digest) != 32:
            raise ValueError(
                f"bundle list line {line_number} metadata is invalid"
            )
        result[relative] = (size, digest)
        folded.add(relative.casefold())
    return result


def _audit_bundle(
    asset_root: Path,
    entries: dict[str, tuple[int, int, bytes]],
    physical: dict[str, tuple[int, bytes]],
    raw_paths: frozenset[str] = frozenset(),
) -> list[Issue]:
    issues: list[Issue] = []
    expected_by_fold: dict[str, str] = {}
    for path, (kind, _size, _digest) in sorted(entries.items()):
        if kind in RANDOM_ACCESS_KINDS:
            expected_by_fold[path.casefold()] = path
    try:
        bundle_data = (asset_root / BUNDLE_NAME).read_bytes()
        records = parse_asset_bundle(bundle_data)
    except (OSError, ValueError) as error:
        return [Issue(
            "bundle_format", BUNDLE_NAME, BUNDLE_NAME, str(error)
        )]
    try:
        listed = _parse_bundle_list(
            (asset_root / BUNDLE_LIST_NAME).read_bytes()
        )
    except (OSError, UnicodeError, ValueError) as error:
        return [Issue(
            "bundle_list_format",
            BUNDLE_LIST_NAME,
            BUNDLE_LIST_NAME,
            str(error),
        )]
    listed_by_fold = {path.casefold(): path for path in listed}
    expected_paths = set(expected_by_fold)
    listed_paths = set(listed_by_fold)
    for missing_fold in sorted(expected_paths - listed_paths):
        missing = expected_by_fold[missing_fold]
        issues.append(Issue(
            "bundle_missing_member",
            BUNDLE_LIST_NAME,
            missing,
            "random-access manifest entry is absent from bundle list",
        ))
    for extra_fold in sorted(listed_paths - expected_paths):
        extra = listed_by_fold[extra_fold]
        issues.append(Issue(
            "bundle_extra_member",
            BUNDLE_LIST_NAME,
            extra,
            "bundle list member is absent from manifest",
        ))
    record_by_hash = {path_hash: (offset, size) for path_hash, offset, size in records}
    for folded in sorted(expected_paths & listed_paths):
        relative = listed_by_fold[folded]
        manifest_relative = expected_by_fold[folded]
        expected_physical = physical.get(relative)
        if expected_physical is None:
            expected_physical = physical.get(manifest_relative)
        listed_size, listed_digest = listed[relative]
        record = record_by_hash.get(bundle_path_hash(relative))
        if record is None:
            issues.append(Issue(
                "bundle_index_missing",
                BUNDLE_NAME,
                relative,
                "path hash is absent from bundle index",
            ))
            continue
        offset, size = record
        member = bundle_data[offset:offset + size]
        if manifest_relative in raw_paths and not member.startswith(MAGIC_COMBAT):
            issues.append(Issue('bundle_auxiliary_storage', BUNDLE_NAME,
                relative, 'streamed performance must remain raw P3B inside the bundle'))
        if (
            size != listed_size
            or hashlib.sha256(member).digest() != listed_digest
        ):
            issues.append(Issue(
                "bundle_payload_mismatch",
                BUNDLE_NAME,
                relative,
                "bundle payload does not match PAL3.PAK.LST",
            ))
        if expected_physical is not None and (listed_size, listed_digest) != expected_physical:
            # LST describes actual bundled bytes, not necessarily the loose
            # P3Z wrapper. Both representations must independently match the
            # manifest's logical length AND digest before allowing expansion.
            equivalent = False
            try:
                loose = decode_storage_blob((asset_root / manifest_relative).read_bytes())
                bundled = decode_storage_blob(member)
                _, expected_size, expected_digest = entries[manifest_relative]
                equivalent = all(len(value) == expected_size and
                    hashlib.sha256(value).digest() == expected_digest
                    for value in (loose, bundled))
            except (OSError, ValueError):
                pass
            if not equivalent:
                issues.append(Issue('bundle_list_metadata', BUNDLE_LIST_NAME,
                    relative, 'bundle and standalone pack do not both match logical manifest metadata'))
    if len(records) != len(listed):
        issues.append(Issue(
            "bundle_count_mismatch",
            BUNDLE_NAME,
            BUNDLE_LIST_NAME,
            f"index={len(records)} list={len(listed)}",
        ))
    return issues


def _audit_coverage(
    report_root: Path,
    entries: dict[str, tuple[int, int, bytes]],
) -> tuple[list[Issue], list[Issue], int, int]:
    report_issues: list[Issue] = []
    opcode_issues: list[Issue] = []
    instruction_count = 0
    opcode_count = 0
    scripts = {
        PurePosixPath(path).stem.upper(): path
        for path, (kind, _size, _digest) in entries.items()
        if kind == ENTRY_SCRIPT
    }
    coverage_files = {
        path.name[:-len("-sce-coverage.json")].upper(): path
        for path in report_root.glob("*-sce-coverage.json")
    }
    for scene in sorted(set(scripts) - set(coverage_files)):
        report_issues.append(Issue(
            "missing_coverage",
            scripts[scene],
            scene,
            "manifest script has no SCE coverage report",
        ))
    for scene in sorted(set(coverage_files) - set(scripts)):
        report_issues.append(Issue(
            "stale_coverage",
            coverage_files[scene].name,
            scene,
            "coverage report has no manifest script",
        ))
    for scene in sorted(set(scripts) & set(coverage_files)):
        path = coverage_files[scene]
        try:
            document = json.loads(path.read_text(encoding="utf-8"))
            opcodes = document["opcodes"]
            summary = document["summary"]
            source = document["source"]
            if (
                document.get("schema_version") != 1
                or not isinstance(opcodes, list)
                or not _hex_digest(source.get("sha256"))
            ):
                raise ValueError("coverage schema/source is invalid")
            observed_opcode = {
                "implemented": 0,
                "placeholder": 0,
                "unsupported": 0,
            }
            observed_instruction = dict.fromkeys(observed_opcode, 0)
            for opcode in opcodes:
                status = opcode["status"]
                if status not in observed_opcode:
                    raise ValueError(f"invalid opcode status {status!r}")
                count = int(opcode["instruction_count"])
                if count <= 0:
                    raise ValueError("opcode instruction count is invalid")
                observed_opcode[status] += 1
                observed_instruction[status] += count
                if status != "implemented":
                    occurrence = opcode.get("first_occurrence", {})
                    opcode_issues.append(Issue(
                        status,
                        path.name,
                        str(opcode.get("opcode", "?")),
                        (
                            f"{opcode.get('name', '?')} count={count} "
                            f"proc={occurrence.get('procedure_id', '?')} "
                            f"pc={occurrence.get('source_pc', '?')}"
                        ),
                    ))
            if (
                summary.get("opcode_status_counts") != observed_opcode
                or summary.get("instruction_status_counts") !=
                    observed_instruction
                or summary.get("opcode_count") != len(opcodes)
                or summary.get("instruction_count") !=
                    sum(observed_instruction.values())
            ):
                raise ValueError("coverage summary does not match opcodes")
            instruction_count += int(summary["instruction_count"])
            opcode_count += int(summary["opcode_count"])
        except (OSError, UnicodeError, ValueError, KeyError, TypeError) as error:
            report_issues.append(Issue(
                "invalid_coverage",
                path.name,
                scene,
                str(error),
            ))
    return report_issues, opcode_issues, instruction_count, opcode_count


def _audit_actor_reports(
    report_root: Path,
) -> tuple[list[Issue], list[Issue]]:
    issues: list[Issue] = []
    advisories: list[Issue] = []
    for path in sorted(report_root.glob("*-actor-requirements.txt")):
        try:
            lines = path.read_text(encoding="utf-8").splitlines()
        except (OSError, UnicodeError) as error:
            issues.append(Issue(
                "invalid_actor_report", path.name, path.name, str(error)
            ))
            continue
        for line_number, line in enumerate(lines, start=1):
            stripped = line.strip()
            if not stripped or stripped.startswith("#"):
                continue
            fields = stripped.split()
            statuses = ISSUE_ACTOR_STATUSES.intersection(fields)
            if not statuses:
                continue
            issue = Issue(
                "actor_reference",
                path.name,
                " ".join(fields[:2]),
                f"line={line_number} status={'+'.join(sorted(statuses))}",
            )
            if statuses in (
                {"AMBIGUOUS-SKIPPED"},
                {"OPTIONAL-SKIPPED"},
                {"FORM-ALTERNATE-SKIPPED"},
                {"RETAIL-NOOP-SKIPPED"},
            ):
                advisories.append(issue)
            else:
                issues.append(issue)
    return issues, advisories


def build_report(asset_root: Path, report_root: Path) -> dict[str, object]:
    asset_root = asset_root.resolve()
    report_root = report_root.resolve()
    entries, manifest_issues = _read_manifest(asset_root)
    auxiliary, auxiliary_issues = _read_performance_references(asset_root, entries)
    expected = dict(entries)
    expected.update(auxiliary)
    file_issues, physical = _audit_manifest_files(asset_root, expected)
    bundle_issues = _audit_bundle(asset_root, expected, physical, frozenset(auxiliary)) if entries else []
    coverage_issues, opcode_issues, instruction_count, opcode_count = (
        _audit_coverage(report_root, entries)
    )
    actor_issues, advisories = _audit_actor_reports(report_root)
    format_issues = sorted(manifest_issues + auxiliary_issues + file_issues + bundle_issues)
    resource_issues = sorted(coverage_issues + actor_issues)
    opcode_issues = sorted(opcode_issues)
    total_issues = (
        len(format_issues) + len(resource_issues) + len(opcode_issues)
    )
    kind_counts = {
        KIND_FORMATS[kind][0]: sum(
            1 for entry_kind, _size, _digest in entries.values()
            if entry_kind == kind
        )
        for kind in sorted(KIND_FORMATS)
    }
    return {
        "schema_version": SCHEMA_VERSION,
        "status": "clean" if total_issues == 0 else "issues",
        "summary": {
            "manifest_entries": len(entries),
            "referenced_auxiliary_entries": len(auxiliary),
            "manifest_kind_counts": kind_counts,
            "coverage_reports": sum(
                1 for _ in report_root.glob("*-sce-coverage.json")
            ),
            "coverage_instruction_count": instruction_count,
            "coverage_opcode_count": opcode_count,
            "format_issue_count": len(format_issues),
            "opcode_issue_count": len(opcode_issues),
            "resource_issue_count": len(resource_issues),
            "advisory_count": len(advisories),
            "total_issue_count": total_issues,
        },
        "format_issues": [asdict(issue) for issue in format_issues],
        "opcode_issues": [asdict(issue) for issue in opcode_issues],
        "resource_issues": [asdict(issue) for issue in resource_issues],
        "advisories": [asdict(issue) for issue in sorted(advisories)],
    }


def render_text_report(report: dict[str, object]) -> str:
    summary = report["summary"]
    assert isinstance(summary, dict)
    lines = [
        "PAL3 COMPLETENESS REPORT V1",
        f"STATUS={str(report['status']).upper()}",
        f"MANIFEST_ENTRIES={summary['manifest_entries']}",
        f"REFERENCED_AUXILIARY_ENTRIES={summary['referenced_auxiliary_entries']}",
        f"COVERAGE_REPORTS={summary['coverage_reports']}",
        f"COVERAGE_INSTRUCTIONS={summary['coverage_instruction_count']}",
        f"COVERAGE_OPCODES={summary['coverage_opcode_count']}",
        f"FORMAT_ISSUES={summary['format_issue_count']}",
        f"OPCODE_ISSUES={summary['opcode_issue_count']}",
        f"RESOURCE_ISSUES={summary['resource_issue_count']}",
        f"ADVISORIES={summary['advisory_count']}",
        f"TOTAL_ISSUES={summary['total_issue_count']}",
    ]
    for section_name in (
        "format_issues", "opcode_issues", "resource_issues", "advisories"
    ):
        lines.append("")
        lines.append(f"[{section_name.upper()}]")
        section = report[section_name]
        assert isinstance(section, list)
        if not section:
            lines.append("NONE")
            continue
        for issue in section:
            assert isinstance(issue, dict)
            lines.append(
                f"{issue['category']}\t{issue['source']}\t"
                f"{issue['reference']}\t{issue['detail']}"
            )
    return "\n".join(lines) + "\n"


def _write_atomic(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_bytes(data)
    temporary.replace(path)


def input_fingerprint(asset_root: Path, report_root: Path) -> str:
    """Hash small inputs and stat every large manifest member for caching."""
    digest = hashlib.sha256()
    digest.update(Path(__file__).read_bytes())
    manifest_path = asset_root / "manifest.p3m"
    try:
        manifest_data = manifest_path.read_bytes()
    except OSError:
        manifest_data = b""
    digest.update(b"manifest\0")
    digest.update(manifest_data)
    try:
        entries = decode_manifest_file_entries(manifest_data)
    except ValueError:
        entries = {}
    stat_paths = set([
        asset_root.joinpath(*PurePosixPath(path).parts)
        for path in entries
    ] + [asset_root / BUNDLE_NAME, asset_root / BUNDLE_LIST_NAME])
    # Include auxiliary files and unexpected generated files as well: adding
    # an unreferenced pack must invalidate a previously clean cached report.
    stat_paths.update(path for path in asset_root.rglob('*')
        if path.is_file() and path.suffix.casefold() in GENERATED_SUFFIXES)
    for path in sorted(stat_paths, key=lambda value: str(value).casefold()):
        try:
            stat = path.stat()
            token = f"{stat.st_size}:{stat.st_mtime_ns}"
        except OSError:
            token = "MISSING"
        try:
            relative = path.relative_to(asset_root).as_posix()
        except ValueError:
            relative = path.name
        digest.update(relative.encode("utf-8"))
        digest.update(b"\0")
        digest.update(token.encode("ascii"))
        digest.update(b"\0")
    small_reports = sorted(
        set(report_root.glob("*-sce-coverage.json")) |
        set(report_root.glob("*-actor-requirements.txt")),
        key=lambda value: value.name.casefold(),
    )
    for path in small_reports:
        digest.update(path.name.encode("utf-8"))
        digest.update(b"\0")
        try:
            digest.update(path.read_bytes())
        except OSError:
            digest.update(b"MISSING")
        digest.update(b"\0")
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--asset-root", type=Path, required=True)
    parser.add_argument("--report-root", type=Path, required=True)
    parser.add_argument("--json-output", type=Path)
    parser.add_argument("--text-output", type=Path)
    parser.add_argument("--fail-on-issues", action="store_true")
    parser.add_argument("--force", action="store_true")
    args = parser.parse_args()
    json_output = args.json_output or args.report_root / DEFAULT_JSON_NAME
    text_output = args.text_output or args.report_root / DEFAULT_TEXT_NAME
    fingerprint = input_fingerprint(args.asset_root, args.report_root)
    report: dict[str, object] | None = None
    cached = False
    if not args.force:
        try:
            candidate = json.loads(json_output.read_text(encoding="utf-8"))
            if (
                candidate.get("schema_version") == SCHEMA_VERSION
                and candidate.get("input_fingerprint") == fingerprint
            ):
                report = candidate
                cached = True
        except (OSError, UnicodeError, ValueError, AttributeError):
            pass
    if report is None:
        report = build_report(args.asset_root, args.report_root)
        report["input_fingerprint"] = fingerprint
    _write_atomic(
        json_output,
        (json.dumps(
            report, ensure_ascii=False, indent=2, sort_keys=True
        ) + "\n").encode("utf-8"),
    )
    _write_atomic(
        text_output, render_text_report(report).encode("utf-8")
    )
    summary = report["summary"]
    assert isinstance(summary, dict)
    print(
        "PAL3 completeness: "
        f"status={report['status']}, cached={str(cached).lower()}, "
        f"entries={summary['manifest_entries']}, "
        f"coverage={summary['coverage_reports']}, "
        f"format={summary['format_issue_count']}, "
        f"opcode={summary['opcode_issue_count']}, "
        f"resource={summary['resource_issue_count']}, "
        f"advisory={summary['advisory_count']}, "
        f"json={json_output}, text={text_output}"
    )
    return 2 if args.fail_on_issues and report["status"] != "clean" else 0


if __name__ == "__main__":
    raise SystemExit(main())
