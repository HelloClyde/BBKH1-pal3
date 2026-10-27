#!/usr/bin/env python3
"""Build and verify a deterministic PAL3 for 9588 source archive."""

from __future__ import annotations

import argparse
import hashlib
import io
import zipfile
from pathlib import Path

from audit_release import ROOT, audit_repository, iter_public_source_files


SOURCE_PREFIX = "PAL3-for9588-source/"
ZIP_TIMESTAMP = (1980, 1, 1, 0, 0, 0)


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _zip_info(name: str) -> zipfile.ZipInfo:
    info = zipfile.ZipInfo(name, ZIP_TIMESTAMP)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 3
    info.external_attr = 0o100644 << 16
    return info


def expected_source_members(root: Path) -> dict[str, Path]:
    return {
        SOURCE_PREFIX + relative.as_posix(): path
        for relative, path in iter_public_source_files(root.resolve())
    }


def build_source_archive(root: Path, output: Path) -> dict[str, object]:
    root = root.resolve()
    report = audit_repository(root)
    if report["status"] != "clean":
        raise ValueError(f"source release audit failed: {report['issues']}")
    members = expected_source_members(root)
    archive = io.BytesIO()
    with zipfile.ZipFile(archive, "w", compresslevel=9) as handle:
        for name, path in sorted(members.items()):
            handle.writestr(_zip_info(name), path.read_bytes())
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(archive.getvalue())
    verified = audit_source_archive(output, root)
    if verified["status"] != "clean":
        output.unlink(missing_ok=True)
        raise ValueError(f"source archive verification failed: {verified['issues']}")
    return verified


def audit_source_archive(archive: Path, root: Path) -> dict[str, object]:
    issues: list[str] = []
    expected = expected_source_members(root)
    try:
        with zipfile.ZipFile(archive, "r") as handle:
            names = handle.namelist()
            if len(names) != len(set(names)):
                issues.append("duplicate archive member")
            actual = set(names)
            if actual != set(expected):
                missing = sorted(set(expected) - actual)
                unexpected = sorted(actual - set(expected))
                if missing:
                    issues.append("missing members: " + ", ".join(missing))
                if unexpected:
                    issues.append("unexpected members: " + ", ".join(unexpected))
            if not issues:
                for name, path in expected.items():
                    if handle.read(name) != path.read_bytes():
                        issues.append(f"member differs from source: {name}")
    except (OSError, zipfile.BadZipFile) as exc:
        issues.append(str(exc))

    return {
        "status": "clean" if not issues else "failed",
        "issues": issues,
        "members": sorted(expected),
        "archive_size": archive.stat().st_size if archive.is_file() else 0,
        "archive_sha256": sha256(archive.read_bytes()) if archive.is_file() else "",
    }


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--verify-only", action="store_true")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    if args.verify_only:
        result = audit_source_archive(args.output, args.root)
    else:
        result = build_source_archive(args.root, args.output)
    print(
        "Source release: "
        f"status={result['status']}, members={len(result['members'])}, "
        f"archive_size={result['archive_size']}, issues={len(result['issues'])}"
    )
    return 0 if result["status"] == "clean" else 1


if __name__ == "__main__":
    raise SystemExit(main())
