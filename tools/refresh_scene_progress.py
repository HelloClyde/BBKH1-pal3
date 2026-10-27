"""Patch original SCN encounter/pickup metadata into existing H1 scene packs.

Geometry, textures, navigation and legacy chest slots remain byte-identical.
The source installation is read only. The manifest is updated for every pack.
Rebuild the resource bundle after running this tool.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent / "legacy_assets"))
from build_assets import collect_treasure_state_slots, prepare_scene_treasures, replace_manifest_entry_metadata, SCENE_SUBSCENES, ACTOR_INITIAL_ACTION_REPAIRS
from pal3_formats import CpkArchive, LzoDecoder, read_scn
from pal3_convert import locate_lzo
from pal3_pack import parse_pack, build_pack, SectionPayload, SectionType
from pal3_storage import decode_storage_blob
from pack_scene import SCN_INFO, SCN_ROLE, SCN_NODE, SCENE_ENCOUNTER, SCENE_PICKUP, encode_scene_progress


def update_pack(data: bytes, scene, source: bytes) -> bytes:
    pack = parse_pack(decode_storage_blob(data))
    roles = bytearray(pack.section(SectionType.SCENE_ROLES).data)
    strings = bytearray(pack.section(SectionType.SCENE_STRINGS).data)
    info = list(SCN_INFO.unpack(bytes(pack.section(SectionType.SCENE_SCN_INFO).data)))
    by_id = {role.index: role for role in scene.roles}
    for offset in range(0, len(roles), SCN_ROLE.size):
        values = list(SCN_ROLE.unpack_from(roles, offset))
        role = by_id.get(values[0])
        if role is None:
            # Some packs contain script-created authoring supplements.
            values[13] = 0
            SCN_ROLE.pack_into(roles, offset, *values)
            continue
        values[8] = role.path_mode
        values[13] = role.flag_0x54
        old_action = bytes(strings[values[12]:]).split(b"\0", 1)[0].decode("ascii")
        if ((role.name.casefold(), old_action.upper()) in ACTOR_INITIAL_ACTION_REPAIRS
                and old_action != role.action_name):
            values[12] = len(strings)
            strings.extend(role.action_name.encode("ascii") + b"\0")
        SCN_ROLE.pack_into(roles, offset, *values)
    encounters, pickups = encode_scene_progress(scene)
    nodes = bytearray(pack.section(SectionType.SCENE_NODES).data)
    node_by_id = {node.index: node for node in scene.nodes}
    for offset in range(0, len(nodes), SCN_NODE.size):
        values = list(SCN_NODE.unpack_from(nodes, offset))
        node = node_by_id.get(values[0])
        if node is not None:
            values[7] = (values[7] & 3) | ((getattr(node, "element_type", 0) & 7) << 2)
            SCN_NODE.pack_into(nodes, offset, *values)
    info[6] = len(strings)
    replaced = {SectionType.SCENE_ROLES, SectionType.SCENE_NODES, SectionType.SCENE_ENCOUNTERS,
                SectionType.SCENE_PICKUPS, SectionType.SCENE_STRINGS, SectionType.SCENE_SCN_INFO}
    sections = [SectionPayload(s.type, bytes(s.data), s.count, s.stride, s.flags)
                for s in pack.sections if s.type not in replaced]
    sections.extend([
        SectionPayload(SectionType.SCENE_SCN_INFO, SCN_INFO.pack(*info), 1, SCN_INFO.size),
        SectionPayload(SectionType.SCENE_STRINGS, bytes(strings), len(strings), 1),
        SectionPayload(SectionType.SCENE_ROLES, bytes(roles), len(roles)//SCN_ROLE.size, SCN_ROLE.size),
        SectionPayload(SectionType.SCENE_NODES, bytes(nodes), len(nodes)//SCN_NODE.size, SCN_NODE.size),
        SectionPayload(SectionType.SCENE_ENCOUNTERS, encounters, len(encounters)//SCENE_ENCOUNTER.size, SCENE_ENCOUNTER.size),
        SectionPayload(SectionType.SCENE_PICKUPS, pickups, len(pickups)//SCENE_PICKUP.size, SCENE_PICKUP.size),
    ])
    digest = hashlib.sha256(b"H1 scene progress v1\0" + source).digest()
    return build_pack(pack.magic, sections, digest, flags=pack.flags)


def refresh(install: Path, output: Path, report_path: Path, decoder=None):
    output = output.resolve()
    if output == install.resolve() or install.resolve() in output.parents:
        raise ValueError("Generated output must be outside the retail installation")
    decoder = decoder or LzoDecoder(locate_lzo(None))
    slots = collect_treasure_state_slots(install / "scene", decoder)
    manifest_path = output / "manifest.p3m"
    manifest = manifest_path.read_bytes()
    records = []
    missing = []
    templates = []
    action_repairs = []
    for archive_path in sorted((install / "scene").glob("*.cpk")):
        archive = CpkArchive(archive_path, decoder)
        for name in archive.entries:
            if not name.endswith(".scn"):
                continue
            scene_name, subscene = archive_path.stem.upper(), Path(name).stem
            relative = f"scene/{scene_name}_{subscene}.p3s"
            target = output / relative
            if not target.exists():
                registered = {name.casefold() for name in SCENE_SUBSCENES.get(scene_name, ())}
                if subscene.casefold() in registered:
                    missing.append(relative)
                else:
                    templates.append(relative)
                continue
            source = archive.read(name)
            original = read_scn(source)
            scene = prepare_scene_treasures(scene_name, subscene, original, slots)
            for before_role, after_role in zip(original.roles, scene.roles):
                if before_role.action_name != after_role.action_name:
                    action_repairs.append({"scene": f"{scene_name}/{subscene}",
                        "role_id": before_role.index, "actor": before_role.name,
                        "source_action": before_role.action_name, "runtime_action": after_role.action_name,
                        "reason": "Original INI and archive omit source action; use authored default idle"})
            before = target.read_bytes()
            replacement = update_pack(before, scene, source)
            if before != replacement:
                temporary = target.with_suffix(".p3s.progress.tmp")
                temporary.write_bytes(replacement)
                temporary.replace(target)
            manifest = replace_manifest_entry_metadata(manifest, relative, replacement, expected_kind=1)
            records.append({"path": relative, "sha256": hashlib.sha256(replacement).hexdigest(),
                "source_sha256": hashlib.sha256(source).hexdigest(),
                "encounters": sum(role.flags == 2 and any(role.monster_ids) for role in scene.roles),
                "pickups": sum(node.node_type in (24, 26) for node in scene.nodes)})
    manifest_path.write_bytes(manifest)
    report = {"scenes": records, "missing": missing, "shared_templates_skipped": templates,
        "source_action_repairs": action_repairs,
        "encounters": sum(row["encounters"] for row in records),
        "pickups": sum(row["pickups"] for row in records),
        "manifest_sha256": hashlib.sha256(manifest).hexdigest()}
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({key: value for key, value in report.items() if key != "scenes"}))
    if missing:
        raise ValueError(f"Missing registered scene packs: {missing}")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()
    refresh(args.install, args.output, args.report)


if __name__ == "__main__":
    main()
