#!/usr/bin/env python3
"""Incrementally rebuild PAL3 combat data without converting all scenes."""

from __future__ import annotations

import argparse
import hashlib
import time
import zlib
from pathlib import Path

from build_assets import (
    COMBAT_RESULT_TEXTS,
    COMBAT_SFX_NAMES,
    ENTRY_AUDIO,
    ENTRY_COMBAT,
    ENTRY_FONT,
    ENTRY_IMAGE,
    ManifestInput,
    build_combat_data_pack,
    upsert_manifest_entries,
    write_atomic,
)
from pack_audio import decode_wave_pcm, encode_audio_pcm
from pack_font import (
    build_font_pack_for_programs,
    locate_font,
    merge_font_packs,
)
from pack_image import (
    COMBAT_COMMAND_ICON_NAMES,
    build_combat_ai_image_pack,
    build_combat_command_image_pack,
    build_combat_list_image_pack,
    build_combat_result_image_pack,
)
from pal3_convert import locate_install, locate_lzo
from pal3_formats import CpkArchive, LzoDecoder
from pal3_pack import (
    MAGIC_COMBAT,
    MAGIC_FONT,
    MAGIC_MANIFEST,
    parse_pack,
)
from pal3_storage import decode_storage_blob, encode_storage_blob


COMBAT_RELATIVE_PATH = "combat/PAL3.p3b"
COMBAT_COMMAND_RELATIVE_PATH = "ui/portrait/COMBATUI.p3i"
COMBAT_AI_RELATIVE_PATH = "ui/portrait/COMBATAIUI.p3i"
COMBAT_LIST_RELATIVE_PATH = "ui/portrait/COMBATLISTUI.p3i"
COMBAT_RESULT_RELATIVE_PATH = "ui/portrait/RESULTUI.p3i"
FONT_RELATIVE_PATH = "ui/PAL3.p3f"


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Rebuild licensed PAL3 combat data in an existing device tree"
        )
    )
    parser.add_argument(
        "--install",
        type=Path,
        required=True,
        help="explicit path to the user's licensed PAL3 installation",
    )
    parser.add_argument("--lzo", type=Path)
    parser.add_argument("--font", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    started = time.perf_counter()
    install = locate_install(args.install)
    lzo_path = locate_lzo(args.lzo)
    base_archive_path = install / "basedata" / "basedata.cpk"
    if not base_archive_path.is_file():
        raise SystemExit(
            f"PAL3 basedata archive not found: {base_archive_path}"
        )

    output = args.output.resolve()
    manifest_path = output / "manifest.p3m"
    combat_path = output / COMBAT_RELATIVE_PATH
    font_path = output / FONT_RELATIVE_PATH
    if (
        not manifest_path.is_file()
        or not combat_path.is_file()
        or not font_path.is_file()
    ):
        raise SystemExit(
            "combat-only rebuild requires an existing complete device "
            f"tree below {output}"
        )

    old_manifest_stored = manifest_path.read_bytes()
    old_combat_stored = combat_path.read_bytes()
    old_font_stored = font_path.read_bytes()
    parse_pack(
        decode_storage_blob(old_manifest_stored), MAGIC_MANIFEST
    )
    parse_pack(decode_storage_blob(old_combat_stored), MAGIC_COMBAT)
    old_font = decode_storage_blob(old_font_stored)
    parse_pack(old_font, MAGIC_FONT)

    archive = CpkArchive(
        base_archive_path,
        LzoDecoder(lzo_path),
    )
    build = build_combat_data_pack(archive)
    result_image = build_combat_result_image_pack(
        archive.read("ui/combat/result/bigwin.tga"),
        archive.read("ui/combat/result/biglose.tga"),
        archive.read("ui/combat/result/back.tga"),
        archive.read("ui/combat/result/panel/levelup.tga"),
        archive.read("ui/combat/result/panel/getitem.tga"),
    )
    command_image = build_combat_command_image_pack(
        archive.read("ui/combat/control/back.tga"),
        tuple(
            archive.read(f"ui/combat/control/{name}1.tga")
            for name in COMBAT_COMMAND_ICON_NAMES
        ),
        tuple(
            archive.read(f"ui/combat/control/{name}3.tga")
            for name in COMBAT_COMMAND_ICON_NAMES
        ),
    )
    list_image = build_combat_list_image_pack(
        archive.read("ui/combat/control/magiclist/magicpanel.tga"),
        archive.read("ui/combat/control/skilllist/skillpanel.tga"),
        archive.read("ui/combat/control/itemlist/itempanel.tga"),
        archive.read("ui/combat/control/itemlist/selpic.tga"),
        archive.read("ui/combat/pointer/pointer.cvd"),
        archive.read("ui/combat/pointer/01.tga"),
    )
    ai_image = build_combat_ai_image_pack(
        archive.read("ui/combat/control/ai/back.tga"),
        tuple(
            archive.read(f"ui/combat/control/ai/ai{state}.tga")
            for state in range(2)
        ),
        tuple(
            archive.read(
                f"ui/combat/control/ai/affirmative{state}.tga"
            )
            for state in range(2)
        ),
        tuple(
            tuple(
                archive.read(
                    f"ui/combat/control/ai/{name}{state}.tga"
                )
                for state in range(2)
            )
            for name in ("attack", "magic", "skill", "item")
        ),
        tuple(
            archive.read(f"ui/combat/control/ai/ok{state}.tga")
            for state in range(3)
        ),
        tuple(
            archive.read(f"ui/combat/control/ai/{name}.tga")
            for name in (
                "jingtian", "xuejian", "longkui", "zixuan",
                "changqing"
            )
        ),
    )
    sfx_entries = tuple(
        ManifestInput(
            ENTRY_AUDIO,
            f"audio/sfx/{name}.p3w",
            encode_audio_pcm(
                decode_wave_pcm(install / "snd" / f"{name}.wav")
            ),
        )
        for name in COMBAT_SFX_NAMES
    )
    result_font_addition = build_font_pack_for_programs(
        (),
        locate_font(args.font),
        extra_texts=COMBAT_RESULT_TEXTS,
    )
    merged_font = merge_font_packs(old_font, result_font_addition)
    parse_pack(merged_font, MAGIC_FONT)
    new_manifest = upsert_manifest_entries(
        old_manifest_stored,
        (
            ManifestInput(
                ENTRY_COMBAT, COMBAT_RELATIVE_PATH, build.pack
            ),
            ManifestInput(
                ENTRY_IMAGE,
                COMBAT_RESULT_RELATIVE_PATH,
                result_image,
            ),
            ManifestInput(
                ENTRY_IMAGE,
                COMBAT_COMMAND_RELATIVE_PATH,
                command_image,
            ),
            ManifestInput(
                ENTRY_IMAGE,
                COMBAT_LIST_RELATIVE_PATH,
                list_image,
            ),
            ManifestInput(
                ENTRY_IMAGE,
                COMBAT_AI_RELATIVE_PATH,
                ai_image,
            ),
            ManifestInput(
                ENTRY_FONT,
                FONT_RELATIVE_PATH,
                merged_font,
            ),
            *sfx_entries,
        ),
    )
    new_combat_stored = encode_storage_blob(build.pack)
    new_manifest_stored = encode_storage_blob(new_manifest)
    parse_pack(
        decode_storage_blob(new_combat_stored), MAGIC_COMBAT
    )
    parse_pack(
        decode_storage_blob(new_manifest_stored), MAGIC_MANIFEST
    )

    write_atomic(combat_path, new_combat_stored)
    write_atomic(
        output / COMBAT_RESULT_RELATIVE_PATH,
        encode_storage_blob(result_image),
    )
    write_atomic(
        output / COMBAT_COMMAND_RELATIVE_PATH,
        encode_storage_blob(command_image),
    )
    write_atomic(
        output / COMBAT_LIST_RELATIVE_PATH,
        encode_storage_blob(list_image),
    )
    write_atomic(
        output / COMBAT_AI_RELATIVE_PATH,
        encode_storage_blob(ai_image),
    )
    write_atomic(font_path, encode_storage_blob(merged_font))
    for entry in sfx_entries:
        write_atomic(output / entry.relative_path, entry.data)
    write_atomic(manifest_path, new_manifest_stored)

    boss = build.database.actors.get(720)
    boss_summary = (
        "missing"
        if boss is None
        else "/".join(str(skill_id) for skill_id in boss.skill_ids)
    )
    elapsed_ms = round((time.perf_counter() - started) * 1000)
    print(f"PAL3 install: {install}")
    print(f"LZO library: {lzo_path}")
    print(
        f"Combat data: {len(build.database.actors)} actors, "
        f"{len(build.database.skills)} skills, "
        f"{len(build.game_items)} items, "
        f"CRC={zlib.crc32(build.pack):08x}"
    )
    print(
        f"Effect visuals: {build.effect_visual_group_count} groups, "
        f"{build.effect_visual_object_count} objects"
    )
    print(f"Tianyaohuang skills: {boss_summary}")
    print(
        f"Combat pack: raw={len(build.pack)} bytes, "
        f"stored={len(new_combat_stored)} bytes, "
        f"SHA256={hashlib.sha256(new_combat_stored).hexdigest()}"
    )
    print(
        f"Manifest: stored={len(new_manifest_stored)} bytes, "
        f"SHA256={hashlib.sha256(new_manifest_stored).hexdigest()}"
    )
    print(
        f"Combat result UI: raw={len(result_image)} bytes, "
        f"path={COMBAT_RESULT_RELATIVE_PATH}"
    )
    print(
        f"Combat command UI: raw={len(command_image)} bytes, "
        f"path={COMBAT_COMMAND_RELATIVE_PATH}"
    )
    print(
        f"Combat list UI: raw={len(list_image)} bytes, "
        f"path={COMBAT_LIST_RELATIVE_PATH}"
    )
    print(
        f"Combat AI UI: raw={len(ai_image)} bytes, "
        f"path={COMBAT_AI_RELATIVE_PATH}"
    )
    print(
        f"Combat result font: raw={len(merged_font)} bytes, "
        f"path={FONT_RELATIVE_PATH}"
    )
    print(
        "Combat SFX: " + ",".join(
            f"{entry.relative_path}={len(entry.data)}"
            for entry in sfx_entries
        )
    )
    print(f"Combat-only rebuild: {elapsed_ms} ms")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
