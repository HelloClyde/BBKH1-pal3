#!/usr/bin/env python3
"""Build and verify an asset-free PAL3 for 9588 binary release archive."""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import zipfile
from pathlib import Path

from audit_release import ROOT, audit_repository


RELEASE_PREFIX = "PAL3-for9588/"
BDA_MEMBER = RELEASE_PREFIX + "仙剑3.bda"
LEGAL_MEMBERS = ("LICENSE", "NOTICE", "THIRD_PARTY.md", "README.md")
REQUIRED_MEMBERS = {
    *(RELEASE_PREFIX + name for name in LEGAL_MEMBERS),
    BDA_MEMBER,
    RELEASE_PREFIX + "release-manifest.json",
    RELEASE_PREFIX + "SHA256SUMS.txt",
}
SDK_COMMIT = "ac4558a4c7d8ffbadf8de8f227cb9869e44d716c"
BDA_SLOT_LIMIT = 208236
ZIP_TIMESTAMP = (1980, 1, 1, 0, 0, 0)


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _zip_info(name: str) -> zipfile.ZipInfo:
    info = zipfile.ZipInfo(name, ZIP_TIMESTAMP)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 3
    info.external_attr = 0o100644 << 16
    return info


def _validate_bda(path: Path) -> bytes:
    if not path.is_file():
        raise ValueError(f"BDA does not exist: {path}")
    data = path.read_bytes()
    if not data:
        raise ValueError("BDA is empty")
    if len(data) > BDA_SLOT_LIMIT:
        raise ValueError(
            f"BDA exceeds the fixed firmware slot: {len(data)} > {BDA_SLOT_LIMIT}"
        )
    return data


def build_release(root: Path, bda: Path, output: Path) -> dict[str, object]:
    """Create a deterministic legal-docs-plus-BDA archive."""

    root = root.resolve()
    source_report = audit_repository(root)
    if source_report["status"] != "clean":
        raise ValueError(f"source release audit failed: {source_report['issues']}")

    bda_data = _validate_bda(bda.resolve())
    payloads = {
        RELEASE_PREFIX + name: (root / name).read_bytes() for name in LEGAL_MEMBERS
    }
    payloads[BDA_MEMBER] = bda_data

    manifest = {
        "schema_version": 1,
        "product": "PAL3 for 9588",
        "engine_license": "Apache-2.0",
        "sdk_commit": SDK_COMMIT,
        "commercial_assets_included": False,
        "runtime_assets": "generated locally by the user from a licensed PAL3 install",
        "runtime_asset_primary_root": r"B:\应用\数据\游戏\PAL3",
        "runtime_asset_fallback_root": r"A:\应用\数据\游戏\PAL3",
        "bda": {
            "member": BDA_MEMBER,
            "size": len(bda_data),
            "sha256": sha256(bda_data),
        },
    }
    manifest_data = (
        json.dumps(manifest, indent=2, sort_keys=True, ensure_ascii=False) + "\n"
    ).encode("utf-8")
    payloads[RELEASE_PREFIX + "release-manifest.json"] = manifest_data

    checksums = "".join(
        f"{sha256(data)}  {name}\n"
        for name, data in sorted(payloads.items())
    ).encode("utf-8")
    payloads[RELEASE_PREFIX + "SHA256SUMS.txt"] = checksums

    output.parent.mkdir(parents=True, exist_ok=True)
    archive = io.BytesIO()
    with zipfile.ZipFile(archive, "w", compresslevel=9) as handle:
        for name, data in sorted(payloads.items()):
            handle.writestr(_zip_info(name), data)
    output.write_bytes(archive.getvalue())

    verified = audit_release_archive(output, root)
    if verified["status"] != "clean":
        output.unlink(missing_ok=True)
        raise ValueError(f"release archive verification failed: {verified['issues']}")
    return verified


def audit_release_archive(archive: Path, root: Path) -> dict[str, object]:
    """Verify exact members, legal files, manifest, hashes, and BDA limits."""

    issues: list[str] = []
    root = root.resolve()
    try:
        with zipfile.ZipFile(archive, "r") as handle:
            names = handle.namelist()
            if len(names) != len(set(names)):
                issues.append("duplicate archive member")
            actual_members = set(names)
            missing = sorted(REQUIRED_MEMBERS - actual_members)
            unexpected = sorted(actual_members - REQUIRED_MEMBERS)
            if missing:
                issues.append("missing members: " + ", ".join(missing))
            if unexpected:
                issues.append("unexpected members: " + ", ".join(unexpected))
            if issues:
                return {"status": "failed", "issues": issues, "members": names}

            payloads = {name: handle.read(name) for name in names}
    except (OSError, zipfile.BadZipFile) as exc:
        return {"status": "failed", "issues": [str(exc)], "members": []}

    for name in LEGAL_MEMBERS:
        member = RELEASE_PREFIX + name
        if payloads[member] != (root / name).read_bytes():
            issues.append(f"legal/readme member differs from source: {name}")

    try:
        manifest = json.loads(
            payloads[RELEASE_PREFIX + "release-manifest.json"].decode("utf-8")
        )
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        manifest = {}
        issues.append(f"invalid release manifest: {exc}")

    bda_data = payloads[BDA_MEMBER]
    if not bda_data or len(bda_data) > BDA_SLOT_LIMIT:
        issues.append(f"invalid BDA size: {len(bda_data)}")
    if manifest.get("commercial_assets_included") is not False:
        issues.append("manifest does not explicitly exclude commercial assets")
    if manifest.get("engine_license") != "Apache-2.0":
        issues.append("manifest engine license mismatch")
    if manifest.get("sdk_commit") != SDK_COMMIT:
        issues.append("manifest SDK commit mismatch")
    bda_manifest = manifest.get("bda", {})
    if bda_manifest.get("member") != BDA_MEMBER:
        issues.append("manifest BDA member mismatch")
    if bda_manifest.get("size") != len(bda_data):
        issues.append("manifest BDA size mismatch")
    if bda_manifest.get("sha256") != sha256(bda_data):
        issues.append("manifest BDA hash mismatch")

    expected_checksum_lines = {
        f"{sha256(data)}  {name}"
        for name, data in payloads.items()
        if name != RELEASE_PREFIX + "SHA256SUMS.txt"
    }
    try:
        actual_checksum_lines = {
            line
            for line in payloads[RELEASE_PREFIX + "SHA256SUMS.txt"]
            .decode("utf-8")
            .splitlines()
            if line
        }
    except UnicodeDecodeError:
        actual_checksum_lines = set()
        issues.append("SHA256SUMS.txt is not UTF-8")
    if actual_checksum_lines != expected_checksum_lines:
        issues.append("SHA256SUMS.txt does not match archive payloads")

    return {
        "status": "clean" if not issues else "failed",
        "issues": issues,
        "members": sorted(payloads),
        "archive_size": archive.stat().st_size,
        "archive_sha256": sha256(archive.read_bytes()),
        "bda_size": len(bda_data),
        "bda_sha256": sha256(bda_data),
        "commercial_assets_included": False if not issues else None,
    }


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--bda", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--verify-only", action="store_true")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    if args.verify_only:
        result = audit_release_archive(args.output, args.root)
    else:
        result = build_release(args.root, args.bda, args.output)
    print(
        "Binary release: "
        f"status={result['status']}, members={len(result.get('members', []))}, "
        f"archive_size={result.get('archive_size', 0)}, "
        f"bda_size={result.get('bda_size', 0)}, "
        f"issues={len(result['issues'])}"
    )
    return 0 if result["status"] == "clean" else 1


if __name__ == "__main__":
    raise SystemExit(main())
