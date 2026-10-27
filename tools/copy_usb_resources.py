"""Copy the verified production resources to the identified H1 SD volume.

Only package-listed resource files are written. No save/config files or other
device content are removed. --preflight is read-only on the connected device.
"""
import argparse
import ctypes
from ctypes import wintypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import time

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "build/resources-movie480/PAL3"
TARGET = Path("G:/应用/数据/游戏/PAL3")
PROGRAM = Path("F:/应用/程序/仙剑3.bda")
PREFIX = "应用/数据/游戏/PAL3/"
OUT = ROOT / "build/hardware-20261025"
PLAN = OUT / "usb-copy-plan.json"
REPORT = OUT / "usb-copy-report.json"


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def volume(root):
    label = ctypes.create_unicode_buffer(261)
    fs = ctypes.create_unicode_buffer(261)
    serial = wintypes.DWORD()
    maximum = wintypes.DWORD()
    flags = wintypes.DWORD()
    api = ctypes.WinDLL("kernel32", use_last_error=True)
    info = api.GetVolumeInformationW
    info.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, wintypes.DWORD,
                     ctypes.POINTER(wintypes.DWORD), ctypes.POINTER(wintypes.DWORD),
                     ctypes.POINTER(wintypes.DWORD), wintypes.LPWSTR, wintypes.DWORD]
    info.restype = wintypes.BOOL
    if not info(str(root), label, len(label), ctypes.byref(serial),
                ctypes.byref(maximum), ctypes.byref(flags), fs, len(fs)):
        raise ctypes.WinError(ctypes.get_last_error())
    dtype = api.GetDriveTypeW
    dtype.argtypes = [wintypes.LPCWSTR]
    dtype.restype = wintypes.UINT
    usage = shutil.disk_usage(root)
    return {"root": str(root), "serial": serial.value, "label": label.value,
            "filesystem": fs.value, "drive_type": dtype(str(root)),
            "total": usage.total, "free": usage.free}


def package_files():
    package = json.loads((ROOT / "dist/仙剑3-H1-480x272-H264完整包.json").read_text(encoding="utf-8"))
    files = []
    for entry in package["files"]:
        if not entry["path"].startswith(PREFIX):
            continue
        relative = entry["path"][len(PREFIX):]
        assert relative and not any(p in (".", "..") for p in Path(relative).parts)
        source = (SOURCE / relative).resolve()
        destination = (TARGET / relative).resolve()
        assert source.is_relative_to(SOURCE.resolve())
        assert destination.is_relative_to(TARGET.resolve())
        assert source.is_file() and source.stat().st_size == entry["size"], relative
        files.append({"relative": relative, "source": str(source),
                      "target": str(destination), "size": entry["size"],
                      "sha256": entry["sha256"]})
    assert len(files) == 247 and sum(f["size"] for f in files) == 932174840
    # Transfer the large asset archive first; publish the manifest last.
    files.sort(key=lambda f: (f["relative"] == "manifest.p3m", -f["size"], f["relative"]))
    return files


def identify():
    # Match the device's observed A/B directory trees, capacities and program.
    assert all((Path("F:/") / name).is_dir() for name in ("BBasic", "系统", "应用"))
    assert all((Path("G:/") / name).is_dir() for name in ("JNATIVE", "PSPAOT", "EEBBK_LMConfig"))
    internal, sd = volume("F:\\"), volume("G:\\")
    assert internal["drive_type"] == 2 and sd["drive_type"] == 2, (internal, sd)
    assert 900_000_000 < internal["total"] < 1_100_000_000
    assert 3_700_000_000 < sd["total"] < 4_100_000_000
    metadata = json.loads((ROOT / "build/b-drive-release/H1PAL3.build.json").read_text(encoding="utf-8"))
    assert sha(PROGRAM) == metadata["sha256"]
    return internal, sd, metadata["sha256"]


def write_json(path, value):
    temporary = path.with_suffix(".json.partial")
    temporary.write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding="utf-8")
    temporary.replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preflight", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(exist_ok=True)
    files = package_files()
    internal, sd, program_sha = identify()
    if args.preflight:
        for item in files:
            assert sha(Path(item["source"])) == item["sha256"], item["relative"]
        assert sd["free"] > sum(f["size"] for f in files) + 64 * 1024 * 1024
        plan = {"internal": internal, "sd": sd, "target": str(TARGET.resolve()),
                "source": str(SOURCE.resolve()), "program_sha256": program_sha,
                "file_count": len(files), "resource_bytes": sum(f["size"] for f in files),
                "source_hashes_verified": True, "files": files}
        write_json(PLAN, plan)
        print(json.dumps({k: v for k, v in plan.items() if k != "files"}, ensure_ascii=False), flush=True)
        return
    plan = json.loads(PLAN.read_text(encoding="utf-8"))
    assert sd["serial"] == plan["sd"]["serial"] and internal["serial"] == plan["internal"]["serial"]
    assert str(TARGET.resolve()) == plan["target"] and files == plan["files"]
    # Required destination bounds are checked again immediately before mutation.
    assert TARGET.resolve().is_relative_to(Path("G:/").resolve())
    assert TARGET.resolve() == Path("G:/应用/数据/游戏/PAL3").resolve()
    pending = sum(item["size"] for item in files if not Path(item["target"]).exists())
    assert sd["free"] >= pending + 32 * 1024 * 1024
    started = time.monotonic()
    report = {"completed": False, "started_unix": time.time(),
              "target": str(TARGET.resolve()), "sd_serial": sd["serial"],
              "program_path": str(PROGRAM), "program_sha256": program_sha,
              "file_count": len(files), "resource_bytes": sum(f["size"] for f in files),
              "files": [], "user_files_removed": False}
    write_json(REPORT, report)
    completed_bytes = 0
    progress_at = started
    try:
        for number, item in enumerate(files, 1):
            source, destination = Path(item["source"]), Path(item["target"])
            already_valid = destination.is_file() and destination.stat().st_size == item["size"] and sha(destination) == item["sha256"]
            if not already_valid:
                if destination.exists():
                    raise RuntimeError("Unexpected differing existing resource; preserve and inspect: " + str(destination))
                destination.parent.mkdir(parents=True, exist_ok=True)
                temporary = destination.with_name(destination.name + ".h1copy.part")
                # Do not overwrite an unexamined partial transfer from another run.
                with source.open("rb") as incoming, temporary.open("xb") as outgoing:
                    digest = hashlib.sha256()
                    written = 0
                    while True:
                        block = incoming.read(1024 * 1024)
                        if not block:
                            break
                        outgoing.write(block)
                        digest.update(block)
                        written += len(block)
                        now = time.monotonic()
                        if now - progress_at >= 8:
                            print(json.dumps({"phase": "copy", "file": item["relative"],
                                "file_bytes": written, "file_total": item["size"],
                                "completed_bytes": completed_bytes + written,
                                "total_bytes": report["resource_bytes"],
                                "seconds": now - started}), flush=True)
                            progress_at = now
                    assert written == item["size"] and digest.hexdigest() == item["sha256"], item["relative"]
                    outgoing.flush()
                    os.fsync(outgoing.fileno())
                print(json.dumps({"phase": "verify", "file": item["relative"], "size": item["size"]}), flush=True)
                assert sha(temporary) == item["sha256"], "Destination hash mismatch: " + item["relative"]
                temporary.rename(destination)
            completed_bytes += item["size"]
            report["files"].append({"relative": item["relative"], "size": item["size"],
                                    "sha256": item["sha256"], "destination_verified": True,
                                    "already_present": already_valid})
            if number % 10 == 0 or number == len(files):
                report["verified_files"] = number
                write_json(REPORT, report)
                print(json.dumps({"phase": "file-complete", "verified_files": number,
                                  "file_count": len(files), "completed_bytes": completed_bytes,
                                  "seconds": time.monotonic() - started}), flush=True)
        assert sha(PROGRAM) == program_sha
        report.update(completed=True, verified_files=len(files),
                      elapsed_seconds=time.monotonic() - started,
                      remaining_free_bytes=shutil.disk_usage("G:/").free,
                      all_destination_hashes_verified=True,
                      usb_mode_retained=True)
        write_json(REPORT, report)
        print(json.dumps({k: v for k, v in report.items() if k != "files"}, ensure_ascii=False), flush=True)
    except BaseException as error:
        report.update(error=str(error), elapsed_seconds=time.monotonic() - started)
        write_json(REPORT, report)
        raise


if __name__ == "__main__":
    main()
