#!/usr/bin/env python3
"""Install generated PAL3 packs into an offline emulator NAND image."""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import sys
from pathlib import Path


ASSET_ROOT = "/应用/数据/游戏/PAL3"
LEGACY_ASSET_ROOT = "/PAL3"
TEST_MARKER_PATH = ASSET_ROOT + "/AUTOTEST.P3T"
PERFORMANCE_LOG_PATH = "/PAL3PERF.LOG"
PERFORMANCE_LOG_CAPACITY = 262144
SAVE_PATH = "/PAL3SAVE.DAT"
SAVE_CAPACITY = 5792
SAVE_SUPPORTED_SIZES = (2184, 5312, 5600, 5704, SAVE_CAPACITY)
BUNDLE_RELATIVE_PATH = "PAL3.PAK"
BUNDLE_LIST_RELATIVE_PATH = "PAL3.PAK.LST"
STARTUP_ASSET_PRIORITY = (
    TEST_MARKER_PATH,
    "/PAL3/manifest.p3m",
    "/PAL3/PAL3.PAK",
    "/PAL3/combat/PAL3.p3b",
    "/PAL3/ui/PAL3.p3f",
    "/PAL3/scene/M01_1.p3s",
    "/PAL3/role/101_J01.p3a",
    "/PAL3/script/M01.p3c",
    "/PAL3/script/Q06.p3c",
    "/PAL3/scene/Q06_q06.p3s",
    "/PAL3/script/M08.p3c",
    "/PAL3/scene/M08_1b.p3s",
    "/PAL3/script/M09.p3c",
    "/PAL3/scene/M09_1.p3s",
    "/PAL3/script/M10.p3c",
    "/PAL3/scene/M10_1.p3s",
    "/PAL3/script/M11.p3c",
    "/PAL3/scene/M11_2.p3s",
    "/PAL3/script/Q09.p3c",
    "/PAL3/scene/Q09_fa.p3s",
    "/PAL3/script/M15.p3c",
    "/PAL3/scene/M15_c.p3s",
    "/PAL3/scene/M15_d.p3s",
    "/PAL3/script/Q10.p3c",
    "/PAL3/scene/Q10_q10.p3s",
    "/PAL3/ui/portrait/101A.p3i",
    "/PAL3/ui/portrait/101B.p3i",
    "/PAL3/ui/portrait/101C.p3i",
    "/PAL3/ui/portrait/101D.p3i",
    "/PAL3/ui/portrait/101e.p3i",
    "/PAL3/ui/portrait/101I.p3i",
    "/PAL3/ui/portrait/101J.p3i",
    "/PAL3/ui/portrait/101k.p3i",
    "/PAL3/ui/portrait/101L.p3i",
    "/PAL3/ui/portrait/102a.p3i",
    "/PAL3/ui/portrait/104A.p3i",
    "/PAL3/ui/portrait/104B.p3i",
    "/PAL3/ui/portrait/104D.p3i",
    "/PAL3/ui/portrait/104E.p3i",
    "/PAL3/ui/portrait/104F.p3i",
    "/PAL3/ui/portrait/104G.p3i",
    "/PAL3/ui/portrait/104H.p3i",
    "/PAL3/ui/portrait/104J.p3i",
    "/PAL3/ui/portrait/104M.p3i",
    "/PAL3/ui/portrait/105A.p3i",
    "/PAL3/ui/portrait/105E.p3i",
    "/PAL3/ui/portrait/108A.p3i",
    "/PAL3/ui/portrait/108B.p3i",
    "/PAL3/ui/portrait/108D.p3i",
    "/PAL3/script/M16.p3c",
    "/PAL3/scene/M16_1.p3s",
    "/PAL3/ui/portrait/216A.p3i",
    "/PAL3/ui/portrait/216B.p3i",
    "/PAL3/ui/portrait/104N.p3i",
    "/PAL3/ui/portrait/101M.p3i",
    "/PAL3/ui/portrait/102C.p3i",
    "/PAL3/ui/portrait/101N.p3i",
    "/PAL3/script/Q07.p3c",
    "/PAL3/scene/Q07_n10.p3s",
    "/PAL3/ui/portrait/KILLFLY.p3i",
    "/PAL3/script/Q08.p3c",
    "/PAL3/scene/Q08_q08.p3s",
    "/PAL3/scene/Q08_q08p.p3s",
    "/PAL3/role/106_C10.p3a",
    "/PAL3/role/106_C12.p3a",
    "/PAL3/role/106_C14.p3a",
    "/PAL3/role/106_J01.p3a",
    "/PAL3/role/106_J05.p3a",
    "/PAL3/role/106_J21.p3a",
    "/PAL3/ui/portrait/102E.p3i",
    "/PAL3/ui/portrait/104K.p3i",
    "/PAL3/ui/portrait/106A.p3i",
    "/PAL3/ui/portrait/106C.p3i",
    "/PAL3/ui/portrait/106E.p3i",
    "/PAL3/ui/portrait/106F.p3i",
    "/PAL3/script/M17.p3c",
    "/PAL3/scene/M17_1.p3s",
    "/PAL3/scene/M17_10.p3s",
    "/PAL3/role/b20_Z1.p3a",
    "/PAL3/role/b20_06.p3a",
    "/PAL3/role/b20_07.p3a",
    "/PAL3/role/b20_19.p3a",
    "/PAL3/role/101_J05.p3a",
    "/PAL3/role/101_J132.p3a",
    "/PAL3/role/101_Z04.p3a",
    "/PAL3/role/104_J05.p3a",
    "/PAL3/role/107_C12.p3a",
    "/PAL3/role/107_C13.p3a",
    "/PAL3/role/107_C14.p3a",
    "/PAL3/role/107_J01.p3a",
    "/PAL3/role/107_J22.p3a",
    "/PAL3/role/107_Z09.p3a",
    "/PAL3/ui/portrait/101G.p3i",
    "/PAL3/ui/portrait/107A.p3i",
    "/PAL3/ui/portrait/107G.p3i",
    "/PAL3/ui/portrait/107H.p3i",
    "/PAL3/ui/portrait/B20A.p3i",
    "/PAL3/ui/portrait/B20B.p3i",
    "/PAL3/role/101_C10.p3a",
    "/PAL3/role/101_C12.p3a",
    "/PAL3/role/101_C13.p3a",
    "/PAL3/role/101_C14.p3a",
    "/PAL3/role/104_J14.p3a",
    "/PAL3/role/105_C13.p3a",
    "/PAL3/role/105_J01.p3a",
    "/PAL3/role/105_J02.p3a",
    "/PAL3/role/105_J20.p3a",
    "/PAL3/ui/portrait/105F.p3i",
)
STARTUP_ASSET_PRIORITY = tuple(
    target
    if target.startswith(ASSET_ROOT + "/")
    else ASSET_ROOT + target.removeprefix("/PAL3")
    for target in STARTUP_ASSET_PRIORITY
)
STARTUP_ASSET_PRIORITY_INDEX = {
    target: index
    for index, target in enumerate(STARTUP_ASSET_PRIORITY)
}


def asset_install_key(item: tuple[str, Path]) -> tuple[int, str]:
    target = item[0]
    return (
        STARTUP_ASSET_PRIORITY_INDEX.get(
            target, len(STARTUP_ASSET_PRIORITY)
        ),
        target,
    )


def digest_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def asset_target(relative: str) -> str:
    return ASSET_ROOT + "/" + relative.strip("/")


def read_include_paths(path: Path) -> set[str]:
    """Read exact asset-relative paths for a bounded regression deploy."""
    result: set[str] = set()
    for line_number, raw_line in enumerate(
        path.read_text(encoding="utf-8").splitlines(), 1
    ):
        relative = raw_line.strip().replace("\\", "/")
        if not relative or relative.startswith("#"):
            continue
        relative = relative.strip("/")
        parts = relative.split("/")
        if any(part in ("", ".", "..") for part in parts):
            raise ValueError(
                f"invalid include path at {path}:{line_number}: "
                f"{raw_line!r}"
            )
        result.add(relative)
    if "manifest.p3m" not in result:
        raise ValueError("incremental asset deploy must include manifest.p3m")
    return result


def read_bundle_members(path: Path) -> dict[str, tuple[int, str]]:
    result: dict[str, tuple[int, str]] = {}
    for line_number, raw_line in enumerate(
        path.read_text(encoding="utf-8").splitlines(), 1
    ):
        fields = raw_line.split("\t")
        if len(fields) != 3:
            raise ValueError(
                f"invalid PAL3 bundle list at {path}:{line_number}"
            )
        relative, raw_size, digest = fields
        relative = relative.replace("\\", "/").strip("/")
        parts = relative.split("/")
        try:
            size = int(raw_size)
        except ValueError as error:
            raise ValueError(
                f"invalid PAL3 bundle size at {path}:{line_number}"
            ) from error
        if (
            not relative
            or any(part in ("", ".", "..") for part in parts)
            or relative in result
            or size <= 0
            or len(digest) != 64
            or any(value not in "0123456789abcdef" for value in digest)
        ):
            raise ValueError(
                f"invalid PAL3 bundle member at {path}:{line_number}"
            )
        result[relative] = (size, digest)
    if not result:
        raise ValueError(f"PAL3 bundle list is empty: {path}")
    return result


def bundle_deploy_requested(include_paths: set[str] | None) -> bool:
    """Return whether this transaction replaces the bundled asset set."""
    return (
        include_paths is None
        or BUNDLE_RELATIVE_PATH in include_paths
    )


def remove_stale_test_marker(fs, sources: dict[str, Path]) -> bool:
    if TEST_MARKER_PATH in sources or not fs.isfile(TEST_MARKER_PATH):
        return False
    fs.remove(TEST_MARKER_PATH)
    return True


def save_preallocation_required(fs) -> bool:
    if not fs.isfile(SAVE_PATH):
        return True
    size = fs.getsize(SAVE_PATH)
    if size == 0:
        return True
    if size not in SAVE_SUPPORTED_SIZES:
        raise ValueError(f"unsupported PAL3 save size: {size}")
    return False


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--emulator-root", type=Path, required=True)
    parser.add_argument("--nand", type=Path, required=True)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument(
        "--include-file",
        type=Path,
        help=(
            "UTF-8 list of exact asset-relative paths for a bounded "
            "regression deploy; manifest.p3m is mandatory"
        ),
    )
    args = parser.parse_args()

    emulator_root = args.emulator_root.resolve()
    nand = args.nand.resolve()
    assets = args.assets.resolve()
    if not emulator_root.is_dir():
        raise SystemExit(f"emulator root not found: {emulator_root}")
    if not nand.is_file():
        raise SystemExit(f"NAND image not found: {nand}")
    if not assets.is_dir():
        raise SystemExit(f"asset directory not found: {assets}")

    include_paths = (
        read_include_paths(args.include_file.resolve())
        if args.include_file else None
    )

    bundle_list_path = assets / BUNDLE_LIST_RELATIVE_PATH
    bundle_members = (
        read_bundle_members(bundle_list_path)
        if bundle_list_path.is_file() else {}
    )
    if bundle_members and not (assets / BUNDLE_RELATIVE_PATH).is_file():
        raise SystemExit(f"PAL3 bundle is missing: {assets}")
    if bundle_members and bundle_deploy_requested(include_paths):
        for relative, (size, digest) in bundle_members.items():
            source = assets.joinpath(*relative.split("/"))
            if (
                not source.is_file()
                or source.stat().st_size != size
                or digest_file(source) != digest
            ):
                raise SystemExit(f"stale PAL3 bundle member: {relative}")

    sources: dict[str, Path] = {}
    expected: dict[str, tuple[int, str]] = {}
    for source in sorted(
        path for path in assets.rglob("*") if path.is_file()
    ):
        relative = source.relative_to(assets).as_posix()
        if relative == BUNDLE_LIST_RELATIVE_PATH:
            continue
        if include_paths is None and relative in bundle_members:
            continue
        if include_paths is not None and relative not in include_paths:
            continue
        target = asset_target(relative)
        sources[target] = source
        expected[target] = (source.stat().st_size, digest_file(source))
    if asset_target("manifest.p3m") not in sources:
        raise SystemExit(f"generated manifest missing: {assets}")
    if include_paths is not None:
        installed_relatives = {
            target.removeprefix(ASSET_ROOT + "/") for target in sources
        }
        missing = sorted(include_paths - installed_relatives)
        if missing:
            raise SystemExit(
                "incremental asset source missing: " + ", ".join(missing)
            )

    sys.path.insert(0, str(emulator_root))
    from emu.qemu.nand_fs import mutate_nand_files, replace_fat_file

    def operation(fs) -> None:
        if include_paths is None and fs.isdir(LEGACY_ASSET_ROOT):
            fs.removetree(LEGACY_ASSET_ROOT)
        remove_stale_test_marker(fs, sources)
        if bundle_deploy_requested(include_paths):
            for relative in bundle_members:
                target = asset_target(relative)
                if fs.isfile(target):
                    fs.remove(target)
        if fs.isfile(PERFORMANCE_LOG_PATH):
            fs.remove(PERFORMANCE_LOG_PATH)
        replace_fat_file(
            fs,
            PERFORMANCE_LOG_PATH,
            io.BytesIO(bytes(PERFORMANCE_LOG_CAPACITY)),
        )
        if save_preallocation_required(fs):
            replace_fat_file(
                fs,
                SAVE_PATH,
                io.BytesIO(bytes(SAVE_CAPACITY)),
            )
        directories = {ASSET_ROOT}
        for target in sources:
            parent = target.rsplit("/", 1)[0]
            while parent and parent != "/":
                directories.add(parent)
                parent = parent.rsplit("/", 1)[0]
        for directory in sorted(directories, key=lambda item: item.count("/")):
            if not fs.isdir(directory):
                fs.makedir(directory, recreate=False)
        # Keep boot and active regression assets away from the final FAT16
        # clusters.  The stock 9588 firmware can resolve metadata there but
        # has been observed returning an empty first fread for the file data.
        for target, source in sorted(
            sources.items(), key=asset_install_key
        ):
            with source.open("rb") as stream:
                replace_fat_file(fs, target, stream)

    def validator(fs) -> None:
        if include_paths is None and fs.isdir(LEGACY_ASSET_ROOT):
            raise ValueError(
                f"legacy PAL3 resource root remains: {LEGACY_ASSET_ROOT}"
            )
        if (
            not fs.isfile(PERFORMANCE_LOG_PATH)
            or fs.getsize(PERFORMANCE_LOG_PATH) !=
                PERFORMANCE_LOG_CAPACITY
        ):
            raise ValueError("preallocated PAL3 performance log missing")
        if (
            not fs.isfile(SAVE_PATH)
            or fs.getsize(SAVE_PATH) not in SAVE_SUPPORTED_SIZES
        ):
            raise ValueError("PAL3 save storage missing")
        for target, (size, digest) in expected.items():
            if not fs.isfile(target):
                raise ValueError(f"installed asset missing: {target}")
            if fs.getsize(target) != size:
                raise ValueError(f"installed asset size mismatch: {target}")
            installed = hashlib.sha256()
            with fs.openbin(target, "r") as stream:
                for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                    installed.update(chunk)
            if installed.hexdigest() != digest:
                raise ValueError(f"installed asset hash mismatch: {target}")
        if include_paths is None:
            for relative in bundle_members:
                target = asset_target(relative)
                if fs.isfile(target):
                    raise ValueError(
                        f"bundled asset was left as a FAT file: {target}"
                    )

    mutate_nand_files(nand, operation, validator=validator)
    print(
        json.dumps(
            {
                "ok": True,
                "nand": str(nand),
                "assets": {
                    target: {"size": size, "sha256": digest}
                    for target, (size, digest) in expected.items()
                },
            },
            ensure_ascii=False,
            indent=2,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
