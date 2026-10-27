#!/usr/bin/env python3
"""Audit the public PAL3 for 9588 source and binary release boundary."""

from __future__ import annotations

import argparse
import ast
import hashlib
import json
import os
import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]

EXCLUDED_DIRECTORY_NAMES = {
    ".deps",
    ".git",
    ".pytest_cache",
    "__pycache__",
    "assets-local",
    "build",
    "tmp",
}

FORBIDDEN_RELEASE_SUFFIXES = {
    ".7z",
    ".a",
    ".ase",
    ".avi",
    ".bda",
    ".bik",
    ".bin",
    ".bmp",
    ".cpk",
    ".cvd",
    ".dat",
    ".dll",
    ".elf",
    ".exe",
    ".gdb",
    ".gif",
    ".jpeg",
    ".jpg",
    ".log",
    ".mp3",
    ".mp4",
    ".mpeg",
    ".mv3",
    ".nand",
    ".nav",
    ".o",
    ".p3a",
    ".p3b",
    ".p3c",
    ".p3f",
    ".p3i",
    ".p3m",
    ".p3s",
    ".p3t",
    ".p3v",
    ".p3w",
    ".pak",
    ".png",
    ".pol",
    ".sav",
    ".sce",
    ".tga",
    ".wav",
    ".zip",
}

REQUIRED_LEGAL_TEXT = {
    "LICENSE": (
        "Apache License",
        "Version 2.0, January 2004",
        "END OF TERMS AND CONDITIONS",
    ),
    "NOTICE": (
        "PAL3 for 9588",
        "Copyright 2026 PAL3 for 9588 contributors",
        "BBK 9588 Native BDA SDK",
        "None of that",
    ),
    "THIRD_PARTY.md": (
        "ac4558a4c7d8ffbadf8de8f227cb9869e44d716c",
        "Apache-2.0",
        "MIT-CMU",
        "GPL-2.0-or-later",
        "FFmpeg",
        "OpenPAL3",
    ),
    "requirements-build.txt": ("Pillow==12.3.0",),
}

REQUIRED_IGNORE_PATTERNS = {
    "/.deps/",
    "/build/",
    "/tmp/",
    "/assets-local/",
    "__pycache__/",
    "*.py[cod]",
    ".pytest_cache/",
    "*.log",
    "*.sav",
}

SDK_LOCK_VALUES = {
    "Commit": "ac4558a4c7d8ffbadf8de8f227cb9869e44d716c",
    "License": "Apache-2.0",
    "LicenseSha256": (
        "C71D239DF91726FC519C6EB72D318EC65820627232B2F796219E87DCF35D0AB4"
    ),
    "NoticeSha256": (
        "5B64E03E2C5D43248127FB5D4E5404A2B3FFEF587ED3ABC67E07BB2ECAEAC4AE"
    ),
    "DataNoticeSha256": (
        "82436CD1A193395564FA432FEBF5B90D609429B299E6D769055FE1D1117702CD"
    ),
}

# PIL is the sole PyPI dependency. bda_packer and emu are imported from the
# separately locked SDK checkout. All three are documented in THIRD_PARTY.md.
EXPECTED_EXTERNAL_IMPORTS = {"PIL", "bda_packer", "emu"}


def _is_excluded(relative: Path) -> bool:
    return any(part in EXCLUDED_DIRECTORY_NAMES for part in relative.parts)


def iter_public_source_files(root: Path):
    """Yield files eligible for a public source distribution."""

    found: list[tuple[Path, Path]] = []
    for current, directories, files in os.walk(root):
        directories[:] = sorted(
            name for name in directories if name not in EXCLUDED_DIRECTORY_NAMES
        )
        current_path = Path(current)
        for name in sorted(files):
            path = current_path / name
            relative = path.relative_to(root)
            if not _is_excluded(relative):
                found.append((relative, path))
    yield from sorted(found, key=lambda item: item[0].as_posix())


def find_forbidden_release_files(root: Path) -> list[str]:
    """Return public-tree files that look like assets or build artifacts."""

    forbidden = []
    for relative, path in iter_public_source_files(root):
        if path.suffix.lower() in FORBIDDEN_RELEASE_SUFFIXES:
            forbidden.append(relative.as_posix())
    return forbidden


def _python_import_roots(path: Path) -> set[str]:
    tree = ast.parse(path.read_text(encoding="utf-8"), filename=str(path))
    result: set[str] = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            result.update(alias.name.split(".", 1)[0] for alias in node.names)
        elif isinstance(node, ast.ImportFrom) and node.module:
            result.add(node.module.split(".", 1)[0])
    return result


def find_external_python_imports(root: Path) -> list[str]:
    """Find non-stdlib imports not implemented by this repository."""

    python_files = [
        path
        for relative, path in iter_public_source_files(root)
        if relative.suffix == ".py"
    ]
    local_modules = {path.stem for path in python_files}
    local_modules.update({"tests", "tools"})
    stdlib = set(sys.stdlib_module_names)
    imports: set[str] = set()
    for path in python_files:
        imports.update(_python_import_roots(path))
    return sorted(imports - local_modules - stdlib - {"__future__"})


def _issue(code: str, path: str, detail: str) -> dict[str, str]:
    return {"code": code, "path": path, "detail": detail}


def _read_lock_values(text: str) -> dict[str, str]:
    values: dict[str, str] = {}
    for key in SDK_LOCK_VALUES:
        match = re.search(rf"\b{re.escape(key)}\s*=\s*'([^']+)'", text)
        if match:
            values[key] = match.group(1)
    return values


def audit_repository(root: Path) -> dict[str, object]:
    """Return a deterministic release-compliance report for *root*."""

    root = root.resolve()
    issues: list[dict[str, str]] = []
    public_files = list(iter_public_source_files(root))

    for name, required_fragments in REQUIRED_LEGAL_TEXT.items():
        path = root / name
        if not path.is_file():
            issues.append(_issue("missing-legal-file", name, "required file is absent"))
            continue
        text = path.read_text(encoding="utf-8")
        for fragment in required_fragments:
            if fragment not in text:
                issues.append(
                    _issue(
                        "incomplete-legal-file",
                        name,
                        f"required text is absent: {fragment}",
                    )
                )

    ignore_path = root / ".gitignore"
    if not ignore_path.is_file():
        issues.append(_issue("missing-ignore-file", ".gitignore", "file is absent"))
        ignore_patterns: set[str] = set()
    else:
        ignore_patterns = {
            line.strip()
            for line in ignore_path.read_text(encoding="utf-8").splitlines()
            if line.strip() and not line.lstrip().startswith("#")
        }
    for pattern in sorted(REQUIRED_IGNORE_PATTERNS - ignore_patterns):
        issues.append(
            _issue("missing-ignore-pattern", ".gitignore", f"missing {pattern}")
        )

    forbidden_files = find_forbidden_release_files(root)
    for path in forbidden_files:
        issues.append(
            _issue(
                "forbidden-release-file",
                path,
                "commercial-resource or generated-binary suffix is not publishable",
            )
        )

    external_imports = find_external_python_imports(root)
    unexpected_imports = set(external_imports) - EXPECTED_EXTERNAL_IMPORTS
    missing_imports = EXPECTED_EXTERNAL_IMPORTS - set(external_imports)
    for name in sorted(unexpected_imports):
        issues.append(
            _issue(
                "unreviewed-python-dependency",
                name,
                "external import is not present in the reviewed dependency set",
            )
        )
    for name in sorted(missing_imports):
        issues.append(
            _issue(
                "dependency-boundary-drift",
                name,
                "reviewed external import is no longer present; refresh the audit",
            )
        )

    lock_path = root / "deps.lock.psd1"
    lock_values: dict[str, str] = {}
    if not lock_path.is_file():
        issues.append(_issue("missing-dependency-lock", "deps.lock.psd1", "file is absent"))
    else:
        lock_values = _read_lock_values(lock_path.read_text(encoding="utf-8"))
        for key, expected in SDK_LOCK_VALUES.items():
            actual = lock_values.get(key)
            if actual != expected:
                issues.append(
                    _issue(
                        "sdk-license-lock-mismatch",
                        "deps.lock.psd1",
                        f"{key}: expected {expected}, got {actual or '<missing>'}",
                    )
                )

    legal_hashes = {
        name: hashlib.sha256((root / name).read_bytes()).hexdigest()
        for name in ("LICENSE", "NOTICE", "THIRD_PARTY.md")
        if (root / name).is_file()
    }
    issues.sort(key=lambda item: (item["code"], item["path"], item["detail"]))
    return {
        "schema_version": 1,
        "status": "clean" if not issues else "failed",
        "root": str(root),
        "public_file_count": len(public_files),
        "forbidden_files": forbidden_files,
        "external_python_imports": external_imports,
        "sdk_lock": lock_values,
        "legal_sha256": legal_hashes,
        "issues": issues,
    }


def write_report(report: dict[str, object], output_directory: Path) -> None:
    output_directory.mkdir(parents=True, exist_ok=True)
    json_path = output_directory / "release-compliance.json"
    text_path = output_directory / "release-compliance.txt"
    json_path.write_text(
        json.dumps(report, indent=2, sort_keys=True, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )
    lines = [
        "PAL3 FOR 9588 RELEASE COMPLIANCE",
        f"STATUS={str(report['status']).upper()}",
        f"PUBLIC_FILES={report['public_file_count']}",
        "EXTERNAL_PYTHON=" + ",".join(report["external_python_imports"]),
        f"FORBIDDEN_FILES={len(report['forbidden_files'])}",
        f"ISSUES={len(report['issues'])}",
    ]
    for issue in report["issues"]:
        lines.append(
            f"ISSUE={issue['code']} PATH={issue['path']} DETAIL={issue['detail']}"
        )
    text_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--output", type=Path)
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    root = args.root.resolve()
    report = audit_repository(root)
    output = args.output or root / "build" / "reports"
    write_report(report, output)
    print(
        "Release compliance: "
        f"status={report['status']}, files={report['public_file_count']}, "
        f"forbidden={len(report['forbidden_files'])}, "
        f"dependencies={len(report['external_python_imports'])}, "
        f"issues={len(report['issues'])}"
    )
    return 0 if report["status"] == "clean" else 1


if __name__ == "__main__":
    raise SystemExit(main())
