"""Package the verified B-drive program update without duplicating game media."""
import hashlib
import json
import shutil
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build/b-drive-release"
DIST = ROOT / "dist"
VERIFY = ROOT / "build/b-drive-verification"


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    bda = BUILD / "H1PAL3.bda"
    metadata = json.loads(bda.with_suffix(".build.json").read_text(encoding="utf-8"))
    assert sha(bda) == metadata["sha256"]
    for name, digest in {**metadata["sources"], **metadata["headers"]}.items():
        assert sha(Path(name)) == digest, name
    proof_paths = [ROOT / "build/reports/host-b-drive.json",
                   VERIFY / "verification.json", VERIFY / "native-aliases.json"]
    proofs = [json.loads(path.read_text(encoding="utf-8")) for path in proof_paths]
    assert all(p["ok"] and p["bda_sha256"] == metadata["sha256"] for p in proofs)
    assert proofs[0]["tests"] == 95 and len(proofs[1]["cases"]) == 7
    assert len(proofs[2]["cases"]) == 4
    assert (VERIFY / "a-only/screen.png").read_bytes() == (VERIFY / "b-only/screen.png").read_bytes()
    entries = [("应用/程序/仙剑3.bda", bda),
               ("安装说明.md", ROOT / "docs/B_DRIVE_RESOURCES.md"),
               ("LICENSE", ROOT / "LICENSE"), ("NOTICE.md", ROOT / "NOTICE.md"),
               ("reference/LICENSE-Apache-2.0", ROOT / "reference/LICENSE"),
               ("reference/P197-NOTICE", ROOT / "reference/NOTICE"),
               ("reference/tinyh264/LICENSE", ROOT / "reference/tinyh264/LICENSE"),
               ("reference/tinyh264/ORIGIN.json", ROOT / "reference/tinyh264/ORIGIN.json")]
    entries += [("verification/" + p.name, p) for p in proof_paths]
    report = {"bda_sha256": metadata["sha256"], "bda_size": bda.stat().st_size,
              "resource_directory": "B:\\应用\\数据\\游戏\\PAL3\\",
              "program_directory": "A:\\应用\\程序\\",
              "resource_media_changed": False, "physical_performance_verified": False,
              "files": [{"path": name, "sha256": sha(path), "size": path.stat().st_size}
                        for name, path in entries]}
    DIST.mkdir(exist_ok=True)
    archive = DIST / "仙剑3-H1-B盘支持更新包.zip"
    temporary = archive.with_suffix(".zip.partial")
    with zipfile.ZipFile(temporary, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as output:
        for name, path in entries:
            output.write(path, name)
        output.writestr("package-manifest.json", json.dumps(report, ensure_ascii=False, indent=2))
    with zipfile.ZipFile(temporary) as output:
        assert output.testzip() is None
        for item in report["files"]:
            assert hashlib.sha256(output.read(item["path"])).hexdigest() == item["sha256"]
        assert not any(Path(n).suffix.lower() in (".dat", ".cfg") for n in output.namelist())
    temporary.replace(archive)
    report.update(archive_sha256=sha(archive), archive_size=archive.stat().st_size)
    archive.with_suffix(".json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    for source, target in [(bda, DIST / "仙剑3.bda"),
                           (bda.with_suffix(".build.json"), DIST / "H1PAL3.build.json"),
                           (bda, ROOT / "build/release/H1PAL3.bda"),
                           (bda.with_suffix(".build.json"), ROOT / "build/release/H1PAL3.build.json")]:
        shutil.copyfile(source, target)
    (DIST / "仙剑3.bda.sha256").write_text(metadata["sha256"] + "  仙剑3.bda\n", encoding="utf-8")
    print(json.dumps({k: v for k, v in report.items() if k != "files"}, ensure_ascii=False))


if __name__ == "__main__":
    main()
