"""Read-only evidence collection for PAL3's unfinished special item systems.

Reads the user's explicit retail installation. Writes only an evidence report;
never changes the installation, generated assets or game runtime.
"""
from __future__ import annotations

import argparse
from collections import Counter
from dataclasses import asdict
import hashlib
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent / "legacy_assets"))
from pal3_formats import CpkArchive, LzoDecoder, read_sce, read_scn
from pal3_convert import locate_install, locate_lzo
from pal3_sce import decode_sce


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def inspect(install: Path, decoder: LzoDecoder) -> dict:
    base = CpkArchive(install / "basedata/basedata.cpk", decoder)
    patterns = re.compile(r"sword|purif|jinghua|m[oj]jian|weapon|fight|monster|enemy|combat|cbdata|magic|treasure|mouse|item", re.I)
    names = [name for name in base.entries if patterns.search(name)]
    data_names = [name for name in names if Path(name).suffix.lower() in (".ini", ".txt", ".dat", ".cfg", ".gdb")]
    data = []
    for name in data_names:
        entry = base.entries[name]
        record = {"path": name, "size": entry.original_size}
        if entry.original_size <= 50000:
            raw = base.read(name)
            record["sha256"] = sha(raw)
            if b"\0" not in raw[:1000]:
                record["text_preview"] = raw[:12000].decode("gbk", errors="replace")
        data.append(record)
    report = {"install": str(install), "basedata_candidate_paths": names,
              "basedata_candidate_tables": data, "scene_scripts": [],
              "item_nodes": [], "monster_roles": [], "errors": []}
    for path in sorted((install / "scene").glob("*.cpk")):
        archive = CpkArchive(path, decoder)
        programs = {}
        for name in archive.entries:
            if not name.endswith(".sce"):
                continue
            try:
                raw = archive.read(name)
                program = decode_sce(read_sce(raw))
                procedures = {proc.source.proc_id: proc for proc in program.procedures}
                programs.update(procedures)
                combat = []
                for proc in program.procedures:
                    commands = [asdict(ins) for ins in proc.instructions
                                if ins.name in ("CombatBoss", "Start_HideFight", "Enable_Sword", "Enable_SwordSkill")]
                    if commands:
                        combat.append({"id": proc.source.proc_id, "name": proc.source.name, "commands": commands})
                report["scene_scripts"].append({"archive": path.name, "script": name,
                    "sha256": sha(raw), "combat_and_sword": combat,
                    "opcode_counts": dict(Counter(ins.name for proc in program.procedures for ins in proc.instructions))})
            except (ValueError, OSError) as error:
                report["errors"].append({"archive": path.name, "path": name, "error": str(error)})
        for name in archive.entries:
            if not name.endswith(".scn"):
                continue
            try:
                scene = read_scn(archive.read(name))
                for node in scene.nodes:
                    proc = programs.get(node.sce_proc_id) if node.sce_proc_id else None
                    if not proc or not any(ins.name == "AddItem" for ins in proc.instructions):
                        continue
                    commands = [asdict(ins) for ins in proc.instructions]
                    report["item_nodes"].append({"archive": path.name, "subscene": name,
                        "node": asdict(node), "procedure": {"id": proc.source.proc_id,
                            "name": proc.source.name, "commands": commands},
                        "opcode_counts": dict(Counter(ins.name for ins in proc.instructions))})
                for role in scene.roles:
                    if role.name.isdigit() and 300 <= int(role.name) < 800:
                        report["monster_roles"].append({"archive": path.name, "subscene": name,
                            "role": asdict(role), "has_script": bool(role.sce_proc_id and role.sce_proc_id in programs)})
            except (ValueError, OSError) as error:
                report["errors"].append({"archive": path.name, "path": name, "error": str(error)})
    report["summary"] = {"script_count": len(report["scene_scripts"]),
        "nodes_with_direct_additem": len(report["item_nodes"]),
        "monster_roles": len(report["monster_roles"]),
        "monster_roles_without_script": sum(not role["has_script"] for role in report["monster_roles"]),
        "errors": len(report["errors"])}
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", required=True, type=Path)
    parser.add_argument("--lzo", type=Path)
    parser.add_argument("--output", type=Path, default=Path(__file__).resolve().parents[1] / "build/reports/special-items.json")
    args = parser.parse_args()
    report = inspect(locate_install(args.install), LzoDecoder(locate_lzo(args.lzo)))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report["summary"]))


if __name__ == "__main__":
    main()
