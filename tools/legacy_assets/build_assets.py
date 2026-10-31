#!/usr/bin/env python3
"""Build device packs from the user's licensed PAL3 Steam installation."""

from __future__ import annotations

import argparse
import hashlib
import struct
import time
import zlib
from collections.abc import Callable, Container, Iterable
from dataclasses import dataclass, replace
from pathlib import Path, PurePosixPath

from pack_audio import (
    decode_mp3_pcm,
    decode_wave_pcm,
    encode_audio_pcm,
)
from pack_movie import (
    MAGIC_MOVIE,
    MOVIE_FULL_HEIGHT,
    MOVIE_FULL_WIDTH,
    MOVIE_HEADER,
    MOVIE_VERSION,
    MOVIE_WIDE_HEIGHT,
    MOVIE_WIDE_WIDTH,
    decode_bink_audio,
    movie_dimensions,
    pack_bink_movie,
)
from pal3_convert import (
    CpkArchive,
    LzoDecoder,
    build_role,
    build_role_from_legacy_path,
    build_role_from_path,
    build_role_from_pol_path,
    build_world_map,
    locate_install,
    locate_lzo,
)
from pal3_formats import (
    CPK_IS_FILE,
    NavCell,
    NavLayer,
    ScnFile,
    read_lgt,
    read_nav,
    read_sce,
    read_scn,
)
from pal3_pack import (
    MAGIC_IMAGE,
    MAGIC_MANIFEST,
    SectionPayload,
    SectionType,
    build_pack,
    parse_pack,
)
from pack_role import encode_actor_pack
from pack_combat import encode_combat_pack
from pal3_effect_linker import read_effect_links
from pal3_effect_sfx import EFFECT_GROUP_SFX_NAMES, effect_sfx_names
from pal3_flex_effect import read_flex_effect_database
from pal3_effect_visual import build_supported_effect_visuals
from pack_scene import encode_scene_pack
from pack_script import encode_script_pack
from pack_font import (
    build_font_pack_for_programs,
    locate_font,
    merge_font_packs,
)
from pack_image import (
    COMBAT_COMMAND_ICON_NAMES,
    build_combat_command_image_pack,
    build_combat_ai_image_pack,
    build_combat_list_image_pack,
    build_combat_result_image_pack,
    build_encamp_image_packs,
    build_game_over_image_pack,
    build_kill_fly_image_pack,
    build_ui_sprite_pack,
    build_ui_image_pack,
)
from pal3_combat_config import (
    read_combat_formation,
    read_combat_level_experience,
    read_combat_scene_elements,
)
from pal3_sce import decode_sce
from pal3_ski import (
    parse_ski_path_ase,
    parse_ski_rewards,
    resample_ski_path,
)
from pal3_gdb import CombatDatabase, GameItem, read_combat_database
from pal3_monster_attrib import (
    merge_monster_skill_loadouts,
    read_monster_skill_loadouts,
)
from pal3_sce_coverage import (
    build_coverage_report,
    write_coverage_report,
)
from pal3_rest import RestDefinition, parse_rest_definition
from pal3_shop import ShopDefinition, parse_shop_definition
from pal3_storage import decode_storage_blob, encode_storage_blob


MANIFEST_INFO = struct.Struct("<4I")
MANIFEST_ENTRY_V1 = struct.Struct("<4I32s")
MANIFEST_ENTRY = struct.Struct("<4I32s5I")
MANIFEST_VERSION = 2
ENTRY_SCENE = 1
ENTRY_ACTOR = 2
ENTRY_SCRIPT = 3
ENTRY_FONT = 4
ENTRY_AUDIO = 5
ENTRY_IMAGE = 6
ENTRY_COMBAT = 7
ENTRY_MOVIE = 8
ACTOR_FLAG_PRELOAD = 0x00000001
PRELOADED_ACTOR_CLIP_COUNT = 30
SAILING_ACTOR_ID = 0xE001
SAILING_ACTOR_ACTION = "ROW"
SKI_ACTOR_SPECS = (
    (
        0xE002,
        "BOARD",
        "role/J13_BOARD.p3a",
        "subgame/skee/weapon/j13.pol",
    ),
    (
        0xE003,
        "ITEM",
        "role/SKI_ITEM.p3a",
        "subgame/skee/skeescene/obstruct/obstruct0.pol",
    ),
    (
        0xE004,
        "BALL",
        "role/SKI_BALL.p3a",
        "subgame/skee/skeescene/ball/ball.pol",
    ),
)
SUMMON_MONSTERS = (
    (7368, "368"),
    (7369, "369"),
    (7370, "370"),
)
SUMMON_ACTOR_CLIPS = tuple(
    (model_id, action)
    for _actor_id, model_id in SUMMON_MONSTERS
    for action in ("Z1", "G", "B")
)
BOSS_TRANSFORM_ACTOR_CLIPS = (
    ("b39", "Z1"),
    ("b39", "G"),
    ("b39", "B"),
)
COMBAT_PARTY_MODELS = ("101", "102", "104", "106", "107")
COMBAT_PARTY_ACTIONS = (
    "Z04", "Z01", "Z05", "Z142", "Z06", "Z12", "Z15",
    "Z17", "Z18", "Z19", "Z20",
)
COMBAT_ENEMY_ACTIONS = ("Z1", "G", "B", "X1", "X2", "X3")
# Retail basedata omits role/380/380.tga even though its five MV3 clips
# reference it.  Model 380 is the alternate three-headed-bird variant of
# model 340 and has the same 327-vertex/524-triangle mesh, so retain the
# licensed family texture instead of making every encounter conversion fail.
ACTOR_TEXTURE_OVERRIDES = {"380": "role/340/340.tga"}
COMBAT_RESULT_SFX_NAMES = (
    "wa001", "wa002", "wd001", "wd002", "wd003"
)
COMBAT_RESULT_TEXTS = (
    "获得经验",
    "获得金钱",
    "升级人数",
    "物品种类",
    "上下翻页",
    "确定继续",
)
COMBAT_SFX_NAMES = tuple(sorted(
    set(COMBAT_RESULT_SFX_NAMES) | set(effect_sfx_names())
))
SFX_VARIANT_FAMILIES = {
    # Q14 requests the retail family stem; Steam ships four authored takes.
    "we021": ("a", "b", "c", "d"),
    # Q01 uses the adjacent family with the same four-take layout.
    "we022": ("a", "b", "c", "d"),
}
LONGKUI_FORM_ALTERNATES = {"105": "106", "106": "105"}
KNOWN_RETAIL_ACTOR_NOOPS = frozenset({
    ("107", "J14"),
    ("211", "J04"),
    ("298", "03"),
})
# Q09/cn02a role11 requests Z5; licensed 230.ini only has 22/Z1/Z2/Z3.
# Retail 0x412605 initializes action50="z1"; Hold's later z5 request is
# rejected by wrapper 0x5370E0/0x536BBC before GotoAction, leaving z1 playing.
# Preserve that observed fallback (see docs/NPC_COMPLETENESS.md).
ACTOR_INITIAL_ACTION_REPAIRS = {("230", "Z5"): "Z1"}


@dataclass(frozen=True)
class ManifestInput:
    kind: int
    relative_path: str
    data: bytes
    actor_id: int = 0
    action: str = ""
    flags: int = 0
    actor_vertex_count: int = 0


@dataclass(frozen=True)
class CombatDataBuild:
    database: CombatDatabase
    game_items: tuple[GameItem, ...]
    pack: bytes
    effect_visual_group_count: int
    effect_visual_object_count: int


ADDITIONAL_ACTOR_CLIPS = (
    # Main-role movement is implicit in RolePathTo/RolePathOut.  Keep Jing
    # Tian and Xue Jian's walk/run clips inside the startup preload window;
    # the remaining party roles load the same baseline when activated.
    ("101", "C02"),
    ("101", "C03"),
    ("104", "C02"),
    ("104", "C03"),
    ("301", "Z1"),
    ("302", "Z1"),
    ("303", "Z1"),
    ("304", "Z1"),
    ("101", "Z01"),
    ("101", "C12"),
    ("101", "C13"),
    ("101", "C05"),
    ("101", "C052"),
    ("332", "Z1"),
    ("332", "X1"),
    ("332", "B"),
    ("259", "Z2"),
    ("101", "C09"),
    ("101", "C10"),
    ("101", "Z04"),
    ("101", "Z17"),
    ("101", "Z18"),
    ("104", "C08"),
    ("104", "J02"),
    ("104", "J03"),
    ("104", "J05"),
    ("104", "J06"),
    ("104", "J10"),
    ("104", "J13"),
    ("104", "Z04"),
    ("104", "J01"),
    ("101", "J28"),
    ("104", "J28"),
    ("101", "C14"),
    ("101", "J15"),
    ("101", "Z19"),
    ("104", "C13"),
    ("104", "C14"),
    ("104", "J14"),
    ("104", "J16"),
    ("104", "J17"),
    ("104", "J18"),
    ("104", "J29"),
    ("107", "C12"),
    ("107", "C14"),
    ("107", "J22"),
    ("107", "J01"),
    ("109", "C11"),
    ("109", "C12"),
    ("109", "C13"),
    ("109", "J01"),
    ("106", "Z04"),
    ("305", "Z1"),
    ("306", "Z1"),
    ("307", "Z1"),
    ("308", "Z1"),
    ("b01", "Z1"),
    ("b01", "07"),
    ("b01", "G"),
    ("b01", "B"),
    ("b02", "Z1"),
    ("b10", "Z1"),
    ("352", "Z1"),
    ("317", "Z1"),
    ("346", "Z1"),
    ("395", "Z1"),
    ("b18", "Z1"),
    ("b19", "Z1"),
    ("102", "C02"),
    ("102", "C03"),
    ("105", "C02"),
    ("105", "C03"),
    ("106", "C02"),
    ("106", "C03"),
    ("107", "C02"),
    ("107", "C03"),
    ("109", "C02"),
    ("109", "C03"),
    ("101", "C15"),
    ("104", "C15"),
    ("105", "C15"),
    ("106", "C15"),
    ("107", "C15"),
) + SUMMON_ACTOR_CLIPS + BOSS_TRANSFORM_ACTOR_CLIPS
ADDITIONAL_ACTOR_TEXTURES = (
    ("109", "C11", "109", "109"),
    ("109", "C11", "109_B", "109B"),
    ("109", "C11", "109_F", "109F"),
    ("109", "C11", "109_J", "109J"),
    ("109", "C11", "109_K", "109K"),
    ("109", "C11", "109_T", "109T"),
    ("109", "C11", "109_W", "109W"),
    ("109", "C11", "109_Y", "109Y"),
)
SCENE_SUBSCENES = {
    "M01": ("1", "2", "3"),
    "M02": ("1", "2", "3", "4"),
    "M03": ("1",),
    "M04": ("1", "2"),
    "M05": ("1", "2", "3"),
    "M06": ("1", "2", "3", "4"),
    "M08": ("1a", "1b", "2", "3", "4"),
    "M09": ("1", "2", "3"),
    "M10": ("1", "2", "3", "4", "5"),
    "M11": ("1", "2"),
    "M15": (
        "1", "2", "3", "4",
        "a", "a1", "b", "b1", "c", "c1", "d", "d1",
    ),
    "M16": ("1", "2", "3", "4", "5", "6"),
    "M17": (
        "1", "2", "3", "4", "5", "6", "7", "8", "9", "10",
    ),
    "M18": ("1", "2", "_b"),
    "M19": ("1", "2", "3", "4"),
    "M20": ("1", "2", "3", "4", "5"),
    "M21": ("1", "2", "3", "4", "5", "6", "7", "8", "9"),
    "M22": ("1", "2", "3", "4", "5", "6"),
    "M23": ("1", "2", "3", "4", "5"),
    "M24": ("1", "2", "3", "4", "5", "6"),
    "M25": ("1", "2", "3", "4"),
    "M26": ("1",),
    "Q01": (
        "1", "1n01", "1n01a", "1n01b", "1n01c", "1n01d",
        "1n01e", "1n02", "1n02a", "1n02b", "1n02c",
        "1n02da", "1n02db", "1n03", "1n03a", "1n03b",
        "1n03c", "1n03da", "1n03db", "1n04", "1n04b",
        "1n04c", "1n04d", "1n05", "1n05d", "1n06", "1n06d",
        "1n07", "1n07a", "1n08", "1n08d", "2", "3", "4", "b",
        "ba", "bn01", "bn01a", "bn01b", "bn01c", "bn02",
        "bn02a", "bn02b", "bn03", "bn03a", "bn04", "bn04a",
        "bn05", "bn05a", "bn06", "bn06a", "bn07", "bn08", "d",
        "dn01", "q01", "s", "sa", "sn01", "sn01a", "sn01b",
        "sn01c", "x", "xa", "xn01", "xn01a", "xn02", "xn02a",
        "xn03", "xn03a", "xn04", "xn04a", "xn04aa", "xn04b",
        "xn04ba", "xn05", "y", "ya", "yn01", "yn01a", "yn02",
        "yn02a", "yn03", "yn03a", "yn03b", "yn04", "yn05",
        "yn05a", "yn05b", "yn06", "yn07", "yn08", "yn09",
        "yn09a", "yn10", "yn10a", "yn10b", "yn11", "yn12",
        "yn13", "yn14", "yn15", "yno2",
    ),
    "Q10": ("q10",),
    "Q11": (
        "q11",
        "n01",
        "n02",
        "n03",
        "n04",
        "n05a",
        "n05b",
        "n05c",
        "n06a",
        "n06b",
        "n06c",
        "n07a",
        "n07b",
        "n07c",
        "n08a",
        "n08b",
        "n09",
        "n10",
        "n11",
        "n12",
    ),
    "Q12": (
        "q12",
        "n01a",
        "n01b",
        "n02a",
        "n02b",
        "n02c",
        "n03",
        "n04",
        "n05",
        "n06",
        "n07",
        "n08",
    ),
    "Q13": (
        "n01", "n01a", "n01b", "n02", "n02a", "n02b", "n02c",
        "n03", "n04", "n05", "n06", "n07", "n07a", "n07b",
        "n07c", "n08", "n09", "n10", "n11", "n12", "n13",
        "q13", "q13a",
    ),
    "Q14": ("q14", "n01", "n02", "n03"),
    "Q15": (
        "q15", "n01a", "n01b", "n01c", "n02a", "n02b",
        "n03", "n04", "n05a", "n05b", "n06", "n07", "n08",
    ),
    "Q16": (
        "q16", "n01", "n01a", "n01b", "n02", "n02a",
        "n02b", "n02c", "n03", "n04", "n05", "n06",
        "n07", "n08", "n08a", "n08b", "n09", "n10",
        "n10a", "n10b", "n11", "n11a", "n11b",
    ),
    "Q17": ("n01", "n02", "n03", "n04", "q17"),
    "Q03": (
        "n01",
        "n01a",
        "n01b",
        "n01c",
        "n02",
        "n02a",
        "n02b",
        "n02c",
        "n03",
        "n04",
        "n05",
        "n06",
        "n07",
        "n08",
        "n09",
        "n09a",
        "n09b",
        "n10",
        "n11",
        "n12",
        "n12a",
        "n12b",
        "q03",
    ),
    "Q04": (
        "n01",
        "n02a",
        "n02b",
        "n03",
        "q04",
        "q04p",
    ),
    "Q05": (
        "n01",
        "n02",
        "n03",
        "n04",
        "n05",
        "n06",
        "n07",
        "n08",
        "n09",
        "n10",
        "n11",
        "n12",
        "n13",
        "n14a",
        "n14b",
        "n15a",
        "n15b",
        "n15c",
        "n16",
        "n17",
        "n18",
        "n19",
        "n20",
        "n21",
        "n22",
        "n23",
        "q05",
    ),
    "Q06": (
        "n01",
        "n01a",
        "n01b",
        "n02",
        "n02a",
        "n02b",
        "n03",
        "n04",
        "n05",
        "n06",
        "n07",
        "n08",
        "n08a",
        "n08b",
        "n09",
        "n09a",
        "n09b",
        "n10",
        "q06",
    ),
    "Q07": (
        "n01",
        "n01a",
        "n02",
        "n02a",
        "n03",
        "n03a",
        "n04",
        "n04a",
        "n05",
        "n05a",
        "n05b",
        "n06",
        "n06a",
        "n06b",
        "n07",
        "n07a",
        "n08",
        "n08a",
        "n08aa",
        "n08b",
        "n08ba",
        "n09",
        "n09a",
        "n10",
        "n11",
        "n11a",
        "q07",
        "q07a",
    ),
    "Q08": (
        "hn01",
        "hn01a",
        "hn02",
        "hn02a",
        "q08",
        "q08f",
        "q08p",
        "qn01",
        "qn01a",
        "qn02",
        "qn02a",
        "qn03",
        "qn03a",
        "qn04",
        "qn04a",
        "qn04f",
        "qn05",
        "qn05a",
        "qn05f",
        "qn06",
        "qn06a",
        "qn07",
        "qn07a",
        "qn08",
        "qn08a",
        "qn09",
        "qn09a",
        "qn09b",
        "qn09c",
        "qn09d",
        "qn10",
        "qn10a",
    ),
    "Q09": (
        "c",
        "ca",
        "cn01",
        "cn01a",
        "cn01b",
        "cn01c",
        "cn02",
        "cn02a",
        "cn02b",
        "cn02c",
        "cn03",
        "cn03a",
        "cn03b",
        "cn04",
        "cn04a",
        "cn05",
        "cn05a",
        "cn06",
        "cn06a",
        "cn07",
        "cn07a",
        "cn08",
        "cn08a",
        "cn08aa",
        "cn08b",
        "cn08ba",
        "cn09",
        "cn10",
        "cn11",
        "cn12",
        "cn13",
        "cn13a",
        "f",
        "fa",
        "fn01",
        "fn02",
        "fn03",
        "fn04",
        "fn05",
        "fn05a",
        "fn05b",
        "fn06",
        "fn06a",
        "fn06b",
        "fn07",
        "fn08",
        "fn09",
        "fn10",
        "fn10a",
        "fn11",
        "fn11a",
    ),
    "Q02": (
        "n01a",
        "n01b",
        "n02a",
        "n02b",
        "n03",
        "n04",
        "n05",
        "n06a",
        "n06b",
        "n07",
        "n08",
        "n09",
        "n10",
        "n11",
        "n12",
        "n13",
        "n14",
        "n14a",
        "n14b",
        "n15",
        "n16",
        "q02",
    ),
    "T01": ("t01",),
    "T02": ("t02",),
}
KNOWN_RETAIL_AVATAR_NOOPS = frozenset({"TJ15"})
KNOWN_RETAIL_PROCEDURE_ALIASES = {
    ("Q01", "1", 389): 390,
    ("Q01", "2", 363): 364,
    ("Q01", "3", 347): 348,
    ("Q01", "4", 331): 332,
}
# Some retail alternate SCNs contain only their variant-specific role records,
# while their own initializer still enables selected roles defined by the base
# SCN in the same chapter.  Keep these relationships explicit: an unexpected
# missing role remains a conversion error instead of becoming a runtime no-op.
KNOWN_RETAIL_ROLE_TEMPLATE_ALIASES = {
    ("Q04", "q04p"): ("q04", (13, 14, 15)),
}
KNOWN_RETAIL_SCRIPT_SCENE_ALIASES = {
    ("Q01", "Q01", "DA"): ("Q01", "d"),
}


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Convert licensed PAL3 data into BBK 9588 packs"
    )
    parser.add_argument(
        "--install",
        type=Path,
        required=True,
        help="explicit path to the user's licensed PAL3 installation",
    )
    parser.add_argument("--lzo", type=Path)
    parser.add_argument("--font", type=Path)
    parser.add_argument("--ffmpeg", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--report-output", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--ski-only",
        action="store_true",
        help="incrementally rebuild only M22/6 skiing assets",
    )
    mode.add_argument(
        "--scene-only",
        metavar="SCENE",
        help="incrementally rebuild one configured scene chapter",
    )
    mode.add_argument(
        "--audio-only",
        action="store_true",
        help="rebuild every manifest audio stream without scene conversion",
    )
    mode.add_argument(
        "--game-over-only",
        action="store_true",
        help="incrementally rebuild the licensed Game Over image",
    )
    mode.add_argument(
        "--opening-only",
        action="store_true",
        help="incrementally add the licensed PAL3 opening movie",
    )
    mode.add_argument(
        "--movies-only",
        action="store_true",
        help="incrementally rebuild movies whose resolution profile changed",
    )
    mode.add_argument(
        "--combat-actors-only",
        action="store_true",
        help="incrementally add every licensed core combat actor clip",
    )
    mode.add_argument(
        "--movement-actors-only",
        action="store_true",
        help=(
            "rebuild licensed main-role walk, run and step-back clips "
            "with retail timing"
        ),
    )
    mode.add_argument(
        "--actor-report-only",
        action="store_true",
        help="refresh actor requirements without rebuilding device assets",
    )
    mode.add_argument(
        "--actor-preloads-only",
        action="store_true",
        help=(
            "apply the current actor preload policy to an existing "
            "manifest without rebuilding licensed assets"
        ),
    )
    return parser.parse_args()


def encode_manifest(entries: list[ManifestInput]) -> bytes:
    strings = bytearray()
    records = bytearray()
    actor_actions: set[tuple[int, str]] = set()
    for entry in entries:
        if entry.kind == ENTRY_ACTOR:
            if (
                not 0 < entry.actor_id <= 0xFFFF
                or not entry.action
                or entry.flags & ~ACTOR_FLAG_PRELOAD
                or not 0 < entry.actor_vertex_count <= 0xFFFF
            ):
                raise ValueError("actor manifest metadata is invalid")
            actor_action = (entry.actor_id, entry.action.upper())
            if actor_action in actor_actions:
                raise ValueError(
                    "duplicate actor/action manifest metadata"
                )
            actor_actions.add(actor_action)
        elif (
            entry.actor_id != 0
            or entry.action
            or entry.flags != 0
            or entry.actor_vertex_count != 0
        ):
            raise ValueError(
                "non-actor manifest entry has actor metadata"
            )
        encoded_path = entry.relative_path.replace(
            "\\", "/"
        ).encode("utf-8")
        encoded_action = entry.action.encode("ascii")
        path_offset = len(strings)
        strings.extend(encoded_path)
        strings.append(0)
        action_offset = 0
        if encoded_action:
            action_offset = len(strings)
            strings.extend(encoded_action)
            strings.append(0)
        records.extend(
            MANIFEST_ENTRY.pack(
                entry.kind,
                path_offset,
                len(encoded_path),
                len(entry.data),
                hashlib.sha256(entry.data).digest(),
                entry.actor_id,
                action_offset,
                len(encoded_action),
                entry.flags,
                entry.actor_vertex_count,
            )
        )
    info = MANIFEST_INFO.pack(
        480, 272, len(entries), MANIFEST_VERSION
    )
    digest = hashlib.sha256()
    digest.update(records)
    digest.update(strings)
    return build_pack(
        MAGIC_MANIFEST,
        [
            SectionPayload(
                SectionType.MANIFEST_INFO,
                info,
                count=1,
                stride=MANIFEST_INFO.size,
            ),
            SectionPayload(
                SectionType.MANIFEST_ENTRIES,
                bytes(records),
                count=len(entries),
                stride=MANIFEST_ENTRY.size,
            ),
            SectionPayload(
                SectionType.STRINGS,
                bytes(strings),
                count=len(strings),
                stride=1,
            ),
        ],
        digest.digest(),
    )


def decode_manifest_paths(data: bytes) -> set[str]:
    pack = parse_pack(decode_storage_blob(data), MAGIC_MANIFEST)
    entries = pack.section(SectionType.MANIFEST_ENTRIES)
    strings = pack.section(SectionType.STRINGS)
    if entries.stride == MANIFEST_ENTRY.size:
        entry_struct = MANIFEST_ENTRY
    elif entries.stride == MANIFEST_ENTRY_V1.size:
        entry_struct = MANIFEST_ENTRY_V1
    else:
        raise ValueError("manifest entry stride mismatch")
    paths: set[str] = set()
    for index in range(entries.count):
        record = entry_struct.unpack_from(
            entries.data, index * entries.stride
        )
        path_offset = record[1]
        path_length = record[2]
        if (
            path_offset > strings.size
            or path_length >= strings.size - path_offset
            or strings.data[path_offset + path_length] != 0
        ):
            raise ValueError("manifest path is out of bounds")
        relative_path = bytes(strings.data[
            path_offset:path_offset + path_length
        ]).decode("utf-8")
        pure = PurePosixPath(relative_path)
        if (
            pure.is_absolute()
            or not pure.parts
            or any(part in ("", ".", "..") for part in pure.parts)
        ):
            raise ValueError(
                f"unsafe manifest path: {relative_path!r}"
            )
        paths.add(pure.as_posix())
    return paths


def decode_manifest_file_entries(
    data: bytes,
) -> dict[str, tuple[int, int, bytes]]:
    """Return v2 path -> (kind, stored size, SHA-256) metadata."""
    pack = parse_pack(decode_storage_blob(data), MAGIC_MANIFEST)
    entries = pack.section(SectionType.MANIFEST_ENTRIES)
    strings = pack.section(SectionType.STRINGS)
    if entries.stride != MANIFEST_ENTRY.size:
        raise ValueError("manifest file metadata requires v2 entries")
    result: dict[str, tuple[int, int, bytes]] = {}
    for index in range(entries.count):
        record = MANIFEST_ENTRY.unpack_from(
            entries.data, index * entries.stride
        )
        path_offset, path_length = record[1], record[2]
        if (
            path_offset > strings.size
            or path_length >= strings.size - path_offset
            or strings.data[path_offset + path_length] != 0
        ):
            raise ValueError("manifest path is out of bounds")
        relative_path = bytes(strings.data[
            path_offset:path_offset + path_length
        ]).decode("utf-8")
        pure = PurePosixPath(relative_path)
        if (
            pure.is_absolute()
            or not pure.parts
            or any(part in ("", ".", "..") for part in pure.parts)
        ):
            raise ValueError(
                f"unsafe manifest path: {relative_path!r}"
            )
        normalized = pure.as_posix()
        if normalized in result:
            raise ValueError(f"duplicate manifest path: {normalized}")
        result[normalized] = (record[0], record[3], bytes(record[4]))
    return result


class ValidatedManifestPaths:
    """Lazily validate only manifest files a focused build will reuse."""

    def __init__(self, output: Path, data: bytes) -> None:
        self.output = output
        self.entries = {
            path.lower(): (path, size, digest)
            for path, (_kind, size, digest) in
            decode_manifest_file_entries(data).items()
        }
        self.cache: dict[str, bool] = {}

    def __contains__(self, relative_path: object) -> bool:
        if not isinstance(relative_path, str):
            return False
        normalized = PurePosixPath(
            relative_path.replace("\\", "/")
        ).as_posix().lower()
        cached = self.cache.get(normalized)
        if cached is not None:
            return cached
        entry = self.entries.get(normalized)
        if entry is None:
            self.cache[normalized] = False
            return False
        canonical, size, digest = entry
        target = self.output.joinpath(*PurePosixPath(canonical).parts)
        try:
            payload = decode_storage_blob(target.read_bytes())
            valid = (
                len(payload) == size
                and hashlib.sha256(payload).digest() == digest
            )
        except (OSError, ValueError):
            valid = False
        self.cache[normalized] = valid
        return valid


def validated_manifest_paths(
    output: Path, data: bytes
) -> ValidatedManifestPaths:
    return ValidatedManifestPaths(output, data)


def movie_pack_needs_refresh(
    path: Path,
    expected_dimensions: tuple[int, int] | None = None,
) -> bool:
    """Return true when a stream is absent, malformed, or uses an old codec."""
    try:
        data = path.read_bytes()
        if len(data) < MOVIE_HEADER.size:
            return True
        (
            magic,
            version,
            header_size,
            width,
            height,
        ) = MOVIE_HEADER.unpack_from(data)[:5]
        native_dimensions = {
            (MOVIE_WIDE_WIDTH, MOVIE_WIDE_HEIGHT),
            (MOVIE_FULL_WIDTH, MOVIE_FULL_HEIGHT),
        }
        dimensions = (width, height)
        return (
            magic != MAGIC_MOVIE
            or version != MOVIE_VERSION
            or header_size != MOVIE_HEADER.size
            or dimensions not in native_dimensions
            or (
                expected_dimensions is not None
                and dimensions != expected_dimensions
            )
        )
    except OSError:
        return True


def pack_named_bink_movie(
    source: bytes,
    name: str,
    ffmpeg: Path | None = None,
):
    del name
    width, height = movie_dimensions(source)
    return pack_bink_movie(
        source, ffmpeg, width=width, height=height
    )


def decode_manifest_actor_entries(
    data: bytes,
) -> set[tuple[int, str, str, int, int]]:
    pack = parse_pack(decode_storage_blob(data), MAGIC_MANIFEST)
    info = pack.section(SectionType.MANIFEST_INFO)
    entries = pack.section(SectionType.MANIFEST_ENTRIES)
    strings = pack.section(SectionType.STRINGS)
    if (
        info.stride != MANIFEST_INFO.size
        or info.count != 1
        or MANIFEST_INFO.unpack_from(info.data)[3] !=
            MANIFEST_VERSION
        or entries.stride != MANIFEST_ENTRY.size
    ):
        raise ValueError("manifest metadata layout mismatch")
    actors: set[tuple[int, str, str, int, int]] = set()
    for index in range(entries.count):
        (
            kind,
            path_offset,
            path_length,
            _size,
            _digest,
            actor_id,
            action_offset,
            action_length,
            flags,
            actor_vertex_count,
        ) = MANIFEST_ENTRY.unpack_from(
            entries.data, index * entries.stride
        )
        if kind != ENTRY_ACTOR:
            continue
        if (
            path_offset > strings.size
            or path_length >= strings.size - path_offset
            or strings.data[path_offset + path_length] != 0
            or action_offset > strings.size
            or action_length >= strings.size - action_offset
            or strings.data[action_offset + action_length] != 0
        ):
            raise ValueError("manifest actor string is out of bounds")
        path = bytes(
            strings.data[path_offset:path_offset + path_length]
        ).decode("utf-8")
        action = bytes(
            strings.data[action_offset:action_offset + action_length]
        ).decode("ascii")
        actors.add(
            (
                actor_id,
                action,
                path,
                flags,
                actor_vertex_count,
            )
        )
    return actors


def replace_manifest_entry_metadata(
    data: bytes,
    relative_path: str,
    replacement: bytes,
    *,
    expected_kind: int | None = None,
) -> bytes:
    """Return a raw manifest with one entry's size/hash replaced.

    Incremental pack builders must keep ``manifest.p3m`` authoritative even
    when the existing manifest is stored through the P3Z1 wrapper.  Rebuild
    the manifest pack rather than patching its payload in place so its body
    CRC and source digest remain valid.
    """
    if not replacement:
        raise ValueError("manifest replacement data is empty")
    requested = PurePosixPath(relative_path)
    if (
        requested.is_absolute()
        or not requested.parts
        or any(part in ("", ".", "..") for part in requested.parts)
    ):
        raise ValueError(
            f"unsafe manifest replacement path: {relative_path!r}"
        )
    normalized_path = requested.as_posix()
    pack = parse_pack(decode_storage_blob(data), MAGIC_MANIFEST)
    info = pack.section(SectionType.MANIFEST_INFO)
    entries = pack.section(SectionType.MANIFEST_ENTRIES)
    strings = pack.section(SectionType.STRINGS)
    if (
        info.count != 1
        or info.stride != MANIFEST_INFO.size
        or entries.stride != MANIFEST_ENTRY.size
        or strings.stride != 1
    ):
        raise ValueError(
            "incremental manifest update requires manifest v2"
        )

    records = bytearray(entries.data)
    replacement_digest = hashlib.sha256(replacement).digest()
    match_count = 0
    for index in range(entries.count):
        record_offset = index * entries.stride
        record = list(MANIFEST_ENTRY.unpack_from(records, record_offset))
        path_offset = record[1]
        path_length = record[2]
        if (
            path_offset > strings.size
            or path_length >= strings.size - path_offset
            or strings.data[path_offset + path_length] != 0
        ):
            raise ValueError("manifest path is out of bounds")
        entry_path = bytes(
            strings.data[path_offset:path_offset + path_length]
        ).decode("utf-8")
        if entry_path != normalized_path:
            continue
        if expected_kind is not None and record[0] != expected_kind:
            raise ValueError(
                f"manifest entry {normalized_path!r} has kind "
                f"{record[0]}, expected {expected_kind}"
            )
        record[3] = len(replacement)
        record[4] = replacement_digest
        MANIFEST_ENTRY.pack_into(records, record_offset, *record)
        match_count += 1
    if match_count != 1:
        raise ValueError(
            f"expected one manifest entry {normalized_path!r}, "
            f"found {match_count}"
        )

    info_data = bytes(info.data)
    entries_data = bytes(records)
    strings_data = bytes(strings.data)
    digest = hashlib.sha256()
    digest.update(info_data)
    digest.update(entries_data)
    digest.update(strings_data)
    section_data = {
        int(SectionType.MANIFEST_INFO): info_data,
        int(SectionType.MANIFEST_ENTRIES): entries_data,
        int(SectionType.STRINGS): strings_data,
    }
    return build_pack(
        MAGIC_MANIFEST,
        (
            SectionPayload(
                section.type,
                section_data.get(section.type, bytes(section.data)),
                count=section.count,
                stride=section.stride,
                flags=section.flags,
            )
            for section in pack.sections
        ),
        digest.digest(),
        flags=pack.flags,
    )


def upsert_manifest_entries(
    data: bytes, replacements: Iterable[ManifestInput]
) -> bytes:
    """Add or replace complete manifest-v2 entries.

    Existing records retain their exact metadata and digest.  This makes a
    focused licensed-resource rebuild independent of the much slower full
    scene conversion while keeping the manifest authoritative.
    """
    incoming = tuple(replacements)
    if not incoming:
        raise ValueError("manifest upsert has no entries")
    pack = parse_pack(decode_storage_blob(data), MAGIC_MANIFEST)
    info = pack.section(SectionType.MANIFEST_INFO)
    entries = pack.section(SectionType.MANIFEST_ENTRIES)
    strings = pack.section(SectionType.STRINGS)
    if (
        info.count != 1
        or info.stride != MANIFEST_INFO.size
        or entries.stride != MANIFEST_ENTRY.size
        or strings.stride != 1
    ):
        raise ValueError("manifest upsert requires manifest v2")
    width, height, entry_count, version = MANIFEST_INFO.unpack_from(
        info.data
    )
    if (
        (width, height) not in ((320, 240), (480, 272))
        or version != MANIFEST_VERSION
        or entry_count != entries.count
    ):
        raise ValueError("manifest info is inconsistent")

    records = bytearray(entries.data)
    string_data = bytearray(strings.data)
    paths: dict[str, int] = {}
    actor_actions: dict[tuple[int, str], str] = {}

    def manifest_string(offset: int, length: int, encoding: str) -> str:
        if (
            offset > len(string_data)
            or length >= len(string_data) - offset
            or string_data[offset + length] != 0
        ):
            raise ValueError("manifest string is out of bounds")
        return bytes(string_data[offset:offset + length]).decode(
            encoding
        )

    for index in range(entries.count):
        record = MANIFEST_ENTRY.unpack_from(
            records, index * MANIFEST_ENTRY.size
        )
        path = manifest_string(record[1], record[2], "utf-8")
        if path in paths:
            raise ValueError(f"duplicate manifest path: {path!r}")
        paths[path] = index
        if record[0] == ENTRY_ACTOR:
            action = manifest_string(record[6], record[7], "ascii")
            key = (record[5], action.upper())
            if key in actor_actions:
                raise ValueError("duplicate actor/action manifest metadata")
            actor_actions[key] = path

    incoming_paths: set[str] = set()
    for entry in incoming:
        requested = PurePosixPath(
            entry.relative_path.replace("\\", "/")
        )
        if (
            requested.is_absolute()
            or not requested.parts
            or any(part in ("", ".", "..") for part in requested.parts)
        ):
            raise ValueError(
                f"unsafe manifest upsert path: {entry.relative_path!r}"
            )
        path = requested.as_posix()
        if path in incoming_paths:
            raise ValueError(f"duplicate manifest upsert path: {path!r}")
        incoming_paths.add(path)
        if not entry.data:
            raise ValueError(f"manifest upsert data is empty: {path!r}")
        if entry.kind == ENTRY_ACTOR:
            if (
                not 0 < entry.actor_id <= 0xFFFF
                or not entry.action
                or not entry.action.isascii()
                or not entry.action.isalnum()
                or len(entry.action) > 11
                or entry.flags & ~ACTOR_FLAG_PRELOAD
                or not 0 < entry.actor_vertex_count <= 0xFFFF
            ):
                raise ValueError("actor manifest metadata is invalid")
            key = (entry.actor_id, entry.action.upper())
            owner = actor_actions.get(key)
            if owner is not None and owner != path:
                raise ValueError("duplicate actor/action manifest metadata")
        elif (
            entry.actor_id != 0
            or entry.action
            or entry.flags != 0
            or entry.actor_vertex_count != 0
        ):
            raise ValueError("non-actor manifest entry has actor metadata")

        encoded_path = path.encode("utf-8")
        encoded_action = entry.action.encode("ascii")
        replacement = (
            entry.kind,
            0,
            len(encoded_path),
            len(entry.data),
            hashlib.sha256(entry.data).digest(),
            entry.actor_id,
            0,
            len(encoded_action),
            entry.flags,
            entry.actor_vertex_count,
        )
        old_index = paths.get(path)
        if old_index is not None:
            old = MANIFEST_ENTRY.unpack_from(
                records, old_index * MANIFEST_ENTRY.size
            )
            old_action = (
                manifest_string(old[6], old[7], "ascii")
                if old[0] == ENTRY_ACTOR else ""
            )
            if (
                old[0] != entry.kind
                or old[5] != entry.actor_id
                or old_action.upper() != entry.action.upper()
                or old[8] != entry.flags
                or old[9] != entry.actor_vertex_count
            ):
                raise ValueError(
                    f"manifest metadata changed for {path!r}"
                )
            replacement = (
                replacement[0], old[1], old[2], replacement[3],
                replacement[4], replacement[5], old[6], old[7],
                replacement[8], replacement[9],
            )
            MANIFEST_ENTRY.pack_into(
                records, old_index * MANIFEST_ENTRY.size, *replacement
            )
            continue

        path_offset = len(string_data)
        string_data.extend(encoded_path)
        string_data.append(0)
        action_offset = 0
        if encoded_action:
            action_offset = len(string_data)
            string_data.extend(encoded_action)
            string_data.append(0)
            actor_actions[(
                entry.actor_id, entry.action.upper()
            )] = path
        records.extend(MANIFEST_ENTRY.pack(
            replacement[0], path_offset, replacement[2], replacement[3],
            replacement[4], replacement[5], action_offset,
            replacement[7], replacement[8], replacement[9],
        ))
        paths[path] = len(paths)

    info_data = MANIFEST_INFO.pack(
        width, height, len(records) // MANIFEST_ENTRY.size, version
    )
    entries_data = bytes(records)
    strings_data = bytes(string_data)
    digest = hashlib.sha256()
    digest.update(info_data)
    digest.update(entries_data)
    digest.update(strings_data)
    return build_pack(
        MAGIC_MANIFEST,
        (
            SectionPayload(
                SectionType.MANIFEST_INFO,
                info_data,
                count=1,
                stride=MANIFEST_INFO.size,
            ),
            SectionPayload(
                SectionType.MANIFEST_ENTRIES,
                entries_data,
                count=len(records) // MANIFEST_ENTRY.size,
                stride=MANIFEST_ENTRY.size,
            ),
            SectionPayload(
                SectionType.STRINGS,
                strings_data,
                count=len(strings_data),
                stride=1,
            ),
        ),
        digest.digest(),
        flags=pack.flags,
    )


def actor_runtime_id(role_id: str) -> int:
    folded = role_id.lower()
    if (
        len(folded) == 3
        and folded[0] == "b"
        and folded[1:].isdigit()
    ):
        return 0xB000 + int(folded[1:])
    value = int(folded)
    if not 0 < value <= 0xFFFF:
        raise ValueError(f"actor ID is out of range: {role_id}")
    return value


def defer_summon_actor_preloads(data: bytes) -> tuple[bytes, int]:
    """Make summon-only combat clips dynamic in a manifest-v2 pack.

    The three Tianyaohuang summons do not exist until skill 29 creates two
    of them. Keeping all nine Z1/G/B clips pinned at boot wastes roughly
    256 KiB in every field scene. The combat runtime loads the selected
    models on demand, so these clips must be unpinned while core, sailing,
    and skiing preloads retain their existing flags.
    """
    pack = parse_pack(decode_storage_blob(data), MAGIC_MANIFEST)
    info = pack.section(SectionType.MANIFEST_INFO)
    entries = pack.section(SectionType.MANIFEST_ENTRIES)
    strings = pack.section(SectionType.STRINGS)
    if (
        info.count != 1
        or info.stride != MANIFEST_INFO.size
        or entries.stride != MANIFEST_ENTRY.size
        or strings.stride != 1
    ):
        raise ValueError("actor preload refresh requires manifest v2")

    deferred = {
        (actor_runtime_id(role_id), action.upper())
        for role_id, action in SUMMON_ACTOR_CLIPS
    }
    found: set[tuple[int, str]] = set()
    records = bytearray(entries.data)
    changed = 0
    for index in range(entries.count):
        offset = index * entries.stride
        record = list(MANIFEST_ENTRY.unpack_from(records, offset))
        if record[0] != ENTRY_ACTOR:
            continue
        action_offset = record[6]
        action_length = record[7]
        if (
            action_offset > strings.size
            or action_length >= strings.size - action_offset
            or strings.data[action_offset + action_length] != 0
        ):
            raise ValueError("manifest actor action is out of bounds")
        action = bytes(
            strings.data[action_offset:action_offset + action_length]
        ).decode("ascii").upper()
        key = (record[5], action)
        if key not in deferred:
            continue
        found.add(key)
        if record[8] & ACTOR_FLAG_PRELOAD:
            record[8] &= ~ACTOR_FLAG_PRELOAD
            MANIFEST_ENTRY.pack_into(records, offset, *record)
            changed += 1
    missing = deferred - found
    if missing:
        rendered = ", ".join(
            f"{actor_id}/{action}"
            for actor_id, action in sorted(missing)
        )
        raise ValueError(f"manifest is missing summon actor clips: {rendered}")

    info_data = bytes(info.data)
    entries_data = bytes(records)
    strings_data = bytes(strings.data)
    digest = hashlib.sha256()
    digest.update(info_data)
    digest.update(entries_data)
    digest.update(strings_data)
    section_data = {
        int(SectionType.MANIFEST_INFO): info_data,
        int(SectionType.MANIFEST_ENTRIES): entries_data,
        int(SectionType.STRINGS): strings_data,
    }
    rebuilt = build_pack(
        MAGIC_MANIFEST,
        (
            SectionPayload(
                section.type,
                section_data.get(section.type, bytes(section.data)),
                count=section.count,
                stride=section.stride,
                flags=section.flags,
            )
            for section in pack.sections
        ),
        digest.digest(),
        flags=pack.flags,
    )
    return encode_storage_blob(rebuilt), changed


def combat_actor_clip_requirements(
    combat_database: CombatDatabase,
    available_paths: Iterable[str],
) -> tuple[tuple[str, str], ...]:
    """Return every licensed core battle clip that the runtime can select."""
    paths = {path.casefold() for path in available_paths}
    requirements = {
        (model_id, action)
        for model_id in COMBAT_PARTY_MODELS
        for action in COMBAT_PARTY_ACTIONS
        if f"role/{model_id}/{action}.mv3".casefold() in paths
    }
    for actor in combat_database.actors.values():
        if actor.actor_type == 0:
            continue
        model_id = actor.model_id.casefold()
        for action in COMBAT_ENEMY_ACTIONS:
            if f"role/{model_id}/{action}.mv3".casefold() in paths:
                requirements.add((model_id, action))
    return tuple(sorted(
        requirements,
        key=lambda requirement: (
            actor_runtime_id(requirement[0]), requirement[1]
        ),
    ))


def actor_default_action(role_id: str) -> str:
    actor_id = actor_runtime_id(role_id)
    if actor_id in (101, 102, 104, 105, 107, 109):
        return "J01"
    if actor_id == 106:
        return "Z04"
    if actor_id == 108:
        return "C01"
    if actor_id == 110:
        return "J02"
    if actor_id == 259:
        return "Z2"
    if actor_id == 289:
        return "30"
    return "Z1"


def scene_actor_requirements(
    scene: ScnFile,
    include_hidden_actions: bool = True,
) -> tuple[tuple[str, str], ...]:
    requirements: set[tuple[str, str]] = set()
    for role in scene.roles:
        role_id = role.name.lower()
        try:
            actor_runtime_id(role_id)
        except ValueError:
            continue
        default_action = actor_default_action(role_id)
        requirements.add((role_id, default_action))
        if len(role.patrol_path) >= 2:
            actor_id = actor_runtime_id(role_id)
            requirements.add((
                role_id,
                (
                    "C03" if role.path_mode == 1 else "C02"
                ) if 101 <= actor_id <= 110 else "Z3",
            ))
        if role.action_name and (
            include_hidden_actions or role.flag_0x54
        ):
            requirements.add((role_id, ACTOR_INITIAL_ACTION_REPAIRS.get(
                (role_id, role.action_name.upper()), role.action_name.upper())))
    return tuple(sorted(requirements))


def classify_missing_actor_requirement(
    requirement: tuple[str, str],
    baseline_requirements: set[tuple[str, str]],
    required_baseline_requirements: set[tuple[str, str]],
    script_requirements: set[tuple[str, str]],
) -> str:
    """Classify one absent retail clip without promoting stale SCN poses."""
    if requirement in required_baseline_requirements or (
        requirement in baseline_requirements
        and requirement in script_requirements
    ):
        return "required"
    if requirement in script_requirements:
        return "ambiguous"
    return "hidden_optional"


def licensed_sfx_sources(
    install: Path, name: str
) -> tuple[tuple[str, Path], ...]:
    normalized = name.casefold()
    if (
        not normalized
        or not normalized.isascii()
        or not normalized.replace("_", "").isalnum()
    ):
        raise ValueError(f"unsafe PAL3 SFX name {name!r}")
    exact = install / "snd" / f"{normalized}.wav"
    if exact.is_file():
        return ((normalized, exact),)
    suffixes = SFX_VARIANT_FAMILIES.get(normalized)
    if suffixes is None:
        raise FileNotFoundError(exact)
    sources = tuple(
        (f"{normalized}{suffix}", install / "snd" / f"{normalized}{suffix}.wav")
        for suffix in suffixes
    )
    missing = [path for _variant, path in sources if not path.is_file()]
    if missing:
        raise FileNotFoundError(missing[0])
    return sources


def actor_clip_source_available(
    entries: Container[str], role_id: str, action: str
) -> bool:
    normalized_role = role_id.casefold()
    normalized_action = action.casefold()
    if f"role/{normalized_role}/{normalized_action}.mv3" in entries:
        return True
    return all(
        path in entries
        for path in (
            f"role/{normalized_role}/{normalized_role}.msh",
            f"role/{normalized_role}/{normalized_action}.mov",
            f"role/{normalized_role}/{normalized_role}.tga",
        )
    )


def actor_alternate_form_requirement(
    entries: Container[str], requirement: tuple[str, str]
) -> tuple[str, str] | None:
    """Return the licensed Long Kui form that actually authors this action."""
    role_id, action = requirement
    alternate = LONGKUI_FORM_ALTERNATES.get(role_id.casefold())
    if alternate is None or not actor_clip_source_available(
        entries, alternate, action
    ):
        return None
    return alternate, action


def known_retail_actor_noop(requirement: tuple[str, str]) -> bool:
    role_id, action = requirement
    return (role_id.casefold(), action.upper()) in KNOWN_RETAIL_ACTOR_NOOPS


def scene_script_actor_requirements(
    scene: ScnFile,
    program: object,
    procedure_ids: Iterable[int] | None = None,
) -> tuple[tuple[str, str], ...]:
    party_models = {
        1: "104",
        2: "105",
        3: "107",
        4: "102",
        5: "109",
    }
    scene_models = {
        role.index: role.name.lower()
        for role in scene.roles
    }
    selected_ids = (
        None if procedure_ids is None else set(procedure_ids)
    )
    requirements: set[tuple[str, str]] = set()
    for procedure in program.procedures:
        if selected_ids is not None and (
            procedure.source.proc_id not in selected_ids
        ):
            continue
        for instruction in procedure.instructions:
            movement = instruction.opcode in (20, 201, 208, 214)
            if instruction.opcode == 22:
                role_id, action, _loop_count = instruction.operands
            elif instruction.opcode == 150:
                role_id, action = instruction.operands
            elif movement:
                role_id = instruction.operands[0]
                action = ""
            else:
                continue
            if (
                not isinstance(role_id, int)
                or (
                    not movement and (
                        not isinstance(action, str)
                        or not action
                        or not action.isascii()
                        or not action.isalnum()
                    )
                )
            ):
                raise ValueError(
                    "invalid script actor/action operands"
                )
            if role_id in (-1, 0):
                models = ("101",)
            else:
                model = scene_models.get(
                    role_id, party_models.get(role_id, "")
                )
                if not model:
                    continue
                # Long Kui keeps SCE role ID 2 while LK_Ghost changes her
                # runtime model between the blue (105) and red (106) forms.
                # A script can therefore request one action in either form,
                # depending on the branch and saved state.  Discover both;
                # the archive availability pass below drops actions that do
                # not exist for one of the two original models.
                models = (
                    ("105", "106") if model == "105" else (model,)
                )
            for model in models:
                try:
                    actor_id = actor_runtime_id(model)
                except ValueError:
                    continue
                if movement:
                    # Ordinary retail NPC movement is implicit in
                    # RolePathTo/RolePathOut/RoleMoveTo/RoleMoveBack.  The
                    # VM asks the runtime for Z3 instead of issuing an
                    # explicit RoleShowAction, so include that authored
                    # clip in the licensed manifest.  Main-role C02/C03/C15
                    # clips are covered by ADDITIONAL_ACTOR_CLIPS.
                    if not 101 <= actor_id <= 110:
                        requirements.add((model, "Z3"))
                else:
                    requirements.add((model, action.upper()))
    return tuple(sorted(requirements))


def script_procedure_references(instruction: object) -> tuple[int, ...]:
    """Return procedure IDs entered indirectly by one retail SCE opcode."""
    operand_indices = {
        16: (0,),       # Call
        29: (1,),       # RoleScript
        107: (0,),      # SKEE_Entry callback
        119: (1, 2, 3), # ShowChatRest callbacks
        127: (1,),      # EntryRow callback
    }.get(instruction.opcode, ())
    references = [int(instruction.operands[index]) for index in operand_indices]
    if instruction.opcode == 112:  # CaveGameEntry exit callback
        references.append(122)
    elif instruction.opcode == 113:  # Start_HideFight result callbacks
        references.extend((1701, 1702))
    return tuple(reference for reference in references if reference != 0)


def scene_reachable_procedure_ids(
    scene_name: str,
    subscene: str,
    scene: ScnFile,
    program: object,
) -> tuple[int, ...]:
    """Scope dependency discovery to entry points reachable in one SCN."""
    procedures = {
        procedure.source.proc_id: procedure
        for procedure in program.procedures
    }
    initializer_name = f"_{scene_name}_{subscene}".casefold()
    roots = {
        int(role.sce_proc_id)
        for role in scene.roles
        if role.sce_proc_id
    } | {
        int(node.sce_proc_id)
        for node in scene.nodes
        if node.sce_proc_id
    }
    roots.update(
        procedure.source.proc_id
        for procedure in program.procedures
        if procedure.source.name.casefold() == initializer_name
    )
    missing_roots = sorted(roots - procedures.keys())
    if missing_roots:
        raise ValueError(
            f"{scene_name}/{subscene} references missing procedures "
            + ",".join(map(str, missing_roots))
        )
    reachable: set[int] = set()
    pending = list(roots)
    while pending:
        procedure_id = pending.pop()
        if procedure_id in reachable:
            continue
        procedure = procedures.get(procedure_id)
        if procedure is None:
            continue
        reachable.add(procedure_id)
        for instruction in procedure.instructions:
            pending.extend(
                reference
                for reference in script_procedure_references(instruction)
                if reference in procedures and reference not in reachable
            )
    return tuple(sorted(reachable))


def apply_scene_procedure_aliases(
    scene_name: str,
    subscene: str,
    scene: ScnFile,
    available_procedures: Container[int],
) -> ScnFile:
    """Repair exact retail SCN roots whose paired exit proc was omitted."""
    normalized_scene = scene_name.upper()
    normalized_subscene = subscene.lower()

    def aliased(procedure_id: int) -> int:
        target = KNOWN_RETAIL_PROCEDURE_ALIASES.get(
            (normalized_scene, normalized_subscene, procedure_id)
        )
        if target is None or procedure_id in available_procedures:
            return procedure_id
        if target not in available_procedures:
            raise ValueError(
                f"{scene_name}/{subscene} retail procedure alias "
                f"{procedure_id}->{target} has no target"
            )
        return target

    roles = tuple(
        replace(role, sce_proc_id=aliased(role.sce_proc_id))
        for role in scene.roles
    )
    nodes = tuple(
        replace(node, sce_proc_id=aliased(node.sce_proc_id))
        for node in scene.nodes
    )
    if roles == scene.roles and nodes == scene.nodes:
        return scene
    return replace(scene, roles=roles, nodes=nodes)


def merge_scene_role_templates(
    scene_name: str,
    subscene: str,
    scene: ScnFile,
    template_subscene: str,
    template_scene: ScnFile,
    role_ids: Iterable[int],
) -> ScnFile:
    """Merge an exact, licensed sibling-SCN role-template dependency."""
    requested = tuple(sorted(set(int(role_id) for role_id in role_ids)))
    if not requested or any(role_id <= 0 for role_id in requested):
        raise ValueError(
            f"{scene_name}/{subscene} has invalid role-template IDs"
        )
    existing_ids = {role.index for role in scene.roles}
    overlap = sorted(existing_ids.intersection(requested))
    if overlap:
        raise ValueError(
            f"{scene_name}/{subscene} role-template alias overlaps roles "
            + ",".join(map(str, overlap))
        )
    template_roles = {role.index: role for role in template_scene.roles}
    missing = sorted(set(requested) - template_roles.keys())
    if missing:
        raise ValueError(
            f"{scene_name}/{template_subscene} lacks role templates "
            + ",".join(map(str, missing))
        )
    inherited = tuple(
        # A template must remain hidden until the target initializer executes
        # RoleActive.  Preserve every other licensed role field verbatim.
        replace(template_roles[role_id], flag_0x54=0)
        for role_id in requested
    )
    return replace(scene, roles=scene.roles + inherited)


def apply_scene_role_template_aliases(
    scene_name: str,
    subscene: str,
    scene: ScnFile,
    scene_archive: CpkArchive,
    program: object,
) -> tuple[ScnFile, tuple[tuple[str, bytes], ...]]:
    """Apply and validate known retail sibling-SCN template aliases."""
    normalized = (scene_name.upper(), subscene.lower())
    alias = KNOWN_RETAIL_ROLE_TEMPLATE_ALIASES.get(normalized)
    if alias is None:
        return scene, ()
    template_subscene, declared_role_ids = alias
    initializer_name = f"_{scene_name}_{subscene}".casefold()
    initializers = tuple(
        procedure
        for procedure in program.procedures
        if procedure.source.name.casefold() == initializer_name
    )
    if len(initializers) != 1:
        raise ValueError(
            f"{scene_name}/{subscene} expected one initializer; "
            f"found {len(initializers)}"
        )
    active_role_ids = {
        int(instruction.operands[0])
        for instruction in initializers[0].instructions
        if instruction.opcode == 28
        and len(instruction.operands) >= 2
        and int(instruction.operands[1]) != 0
    }
    existing_ids = {role.index for role in scene.roles}
    missing_active_ids = tuple(sorted(active_role_ids - existing_ids))
    if missing_active_ids != tuple(sorted(declared_role_ids)):
        raise ValueError(
            f"{scene_name}/{subscene} role-template alias expected "
            f"{tuple(sorted(declared_role_ids))}, initializer needs "
            f"{missing_active_ids}"
        )
    template_path = f"{template_subscene}.scn"
    template_data = scene_archive.read(template_path)
    merged = merge_scene_role_templates(
        scene_name,
        subscene,
        scene,
        template_subscene,
        read_scn(template_data),
        declared_role_ids,
    )
    return merged, ((template_path, template_data),)


def apply_script_scene_aliases(
    source_scene: str, program: object
) -> object:
    """Repair exact retail LoadScene targets whose SCN was never shipped."""
    normalized_source = source_scene.upper()
    procedures = []
    for procedure in program.procedures:
        instructions = []
        for instruction in procedure.instructions:
            if instruction.opcode == 63:
                target_scene = str(instruction.operands[0])
                target_subscene = str(instruction.operands[1])
                target = KNOWN_RETAIL_SCRIPT_SCENE_ALIASES.get((
                    normalized_source,
                    target_scene.upper(),
                    target_subscene.upper(),
                ))
                if target is not None:
                    instruction = replace(
                        instruction, operands=target
                    )
            instructions.append(instruction)
        procedures.append(
            replace(procedure, instructions=tuple(instructions))
        )
    return replace(program, procedures=tuple(procedures))


def flow_script_actor_requirements(
    entry_scenes: Iterable[tuple[str, str, ScnFile]],
    program: object,
    resolve_scene: Callable[[str, str], ScnFile],
    resolve_program: Callable[[str], object] | None = None,
) -> tuple[tuple[str, str], ...]:
    """Follow calls, branches and cross-script LoadScene transitions."""
    entries = tuple(entry_scenes)
    if not entries:
        return ()
    programs: dict[str, object] = {}
    procedures_by_program: dict[str, dict[int, object]] = {}
    indices_by_program: dict[str, dict[int, dict[int, int]]] = {}

    def register_program(key: str, selected_program: object) -> str:
        folded = key.casefold()
        if folded in programs:
            return folded
        programs[folded] = selected_program
        procedures = {
            procedure.source.proc_id: procedure
            for procedure in selected_program.procedures
        }
        procedures_by_program[folded] = procedures
        indices_by_program[folded] = {
            procedure_id: {
                instruction.pc: index
                for index, instruction in enumerate(procedure.instructions)
            }
            for procedure_id, procedure in procedures.items()
        }
        return folded

    for scene_name, _subscene, _scene in entries:
        register_program(scene_name, program)

    def program_key_for_scene(scene_name: str) -> str:
        folded = scene_name.casefold()
        if folded in programs:
            return folded
        selected = (
            resolve_program(scene_name)
            if resolve_program is not None else program
        )
        return register_program(folded, selected)

    scenes: dict[tuple[str, str], ScnFile] = {}
    pending: list[tuple[object, ...]] = []
    for scene_name, subscene, scene in entries:
        key = (scene_name.casefold(), subscene.casefold())
        scenes[key] = scene
        script_key = program_key_for_scene(scene_name)
        procedures = procedures_by_program[script_key]
        root_ids = {
            int(role.sce_proc_id)
            for role in scene.roles
            if role.sce_proc_id
        } | {
            int(node.sce_proc_id)
            for node in scene.nodes
            if node.sce_proc_id
        }
        initializer = f"_{scene_name}_{subscene}".casefold()
        root_ids.update(
            procedure.source.proc_id
            for procedure in programs[script_key].procedures
            if procedure.source.name.casefold() == initializer
        )
        for procedure_id in root_ids:
            if procedure_id not in procedures:
                raise ValueError(
                    f"{scene_name}/{subscene} references missing "
                    f"procedure {procedure_id}"
                )
            pending.append((
                script_key, procedure_id, 0, key, script_key, 0, -1, ()
            ))

    party_models = {
        1: "104",
        2: "105",
        3: "107",
        4: "102",
        5: "109",
    }
    requirements: set[tuple[str, str]] = set()
    visited: set[tuple[object, ...]] = set()

    def instruction_index(
        script_key: str, procedure_id: int, source_pc: int
    ) -> int:
        procedure = procedures_by_program[script_key][procedure_id]
        if source_pc == len(procedure.source.code):
            return len(procedure.instructions)
        try:
            return indices_by_program[script_key][procedure_id][source_pc]
        except KeyError as error:
            raise ValueError(
                f"script {script_key} procedure {procedure_id} "
                "branches to invalid pc "
                f"{source_pc}"
            ) from error

    while pending:
        state = pending.pop()
        if state in visited:
            continue
        visited.add(state)
        (
            frame_script_key,
            procedure_id,
            index,
            scene_key,
            active_script_key,
            controlled_role,
            longkui_ghost,
            call_stack,
        ) = state
        procedures = procedures_by_program[frame_script_key]
        procedure = procedures[procedure_id]
        if index >= len(procedure.instructions):
            if call_stack:
                (
                    return_script_key,
                    return_procedure,
                    return_index,
                ) = call_stack[-1]
                pending.append((
                    return_script_key,
                    return_procedure,
                    return_index,
                    scene_key,
                    active_script_key,
                    controlled_role,
                    longkui_ghost,
                    call_stack[:-1],
                ))
            continue
        instruction = procedure.instructions[index]
        next_index = index + 1
        if instruction.opcode == 3:
            pending.append((
                frame_script_key,
                procedure_id,
                instruction_index(
                    frame_script_key,
                    procedure_id,
                    int(instruction.operands[0]),
                ),
                scene_key,
                active_script_key,
                controlled_role,
                longkui_ghost,
                call_stack,
            ))
            continue
        if instruction.opcode == 12:
            pending.append((
                frame_script_key,
                procedure_id,
                instruction_index(
                    frame_script_key,
                    procedure_id,
                    int(instruction.operands[0]),
                ),
                scene_key,
                active_script_key,
                controlled_role,
                longkui_ghost,
                call_stack,
            ))
            pending.append((
                frame_script_key,
                procedure_id,
                next_index,
                scene_key,
                active_script_key,
                controlled_role,
                longkui_ghost,
                call_stack,
            ))
            continue
        if instruction.opcode == 16:
            target = int(instruction.operands[0])
            target_procedures = procedures_by_program[active_script_key]
            if target not in target_procedures:
                raise ValueError(
                    f"script {frame_script_key} procedure {procedure_id} "
                    f"calls missing {target} in active script "
                    f"{active_script_key}"
                )
            if len(call_stack) >= 8:
                raise ValueError("script dependency call depth exceeds 8")
            pending.append((
                active_script_key,
                target,
                0,
                scene_key,
                active_script_key,
                controlled_role,
                longkui_ghost,
                (*call_stack, (
                    frame_script_key, procedure_id, next_index
                )),
            ))
            continue
        if instruction.opcode == 63:
            target_scene = str(instruction.operands[0])
            target_subscene = str(instruction.operands[1])
            scene_key = (
                target_scene.casefold(), target_subscene.casefold()
            )
            if scene_key not in scenes:
                scenes[scene_key] = resolve_scene(
                    target_scene, target_subscene
                )
            active_script_key = program_key_for_scene(target_scene)
        elif instruction.opcode == 204:
            controlled_role = int(instruction.operands[0])
        elif instruction.opcode == 42:
            ghost_value = int(instruction.operands[0])
            longkui_ghost = 1 if ghost_value else 0
        elif instruction.opcode in (22, 150):
            role_id, action = instruction.operands[:2]
            if not isinstance(role_id, int) or not isinstance(action, str):
                raise ValueError("invalid script actor/action operands")
            resolved_role = (
                controlled_role if role_id == -1 else role_id
            )
            if resolved_role == 0:
                models = ("101",)
            else:
                scene = scenes[scene_key]
                scene_models = {
                    role.index: role.name.lower()
                    for role in scene.roles
                }
                model = scene_models.get(
                    resolved_role, party_models.get(resolved_role, "")
                )
                if not model:
                    models = ()
                elif (
                    resolved_role == 2
                    and model in ("105", "106")
                    and longkui_ghost >= 0
                ):
                    models = (
                        "106" if longkui_ghost else "105",
                    )
                else:
                    # The SCN model is the story-authoritative initial form.
                    # LK_Ghost above changes it when the script requests so.
                    models = (model,)
            for model in models:
                actor_runtime_id(model)
                requirements.add((model, action.upper()))

        if instruction.opcode != 16:
            active_procedures = procedures_by_program[active_script_key]
            for callback in script_procedure_references(instruction):
                if callback in active_procedures:
                    pending.append((
                        active_script_key,
                        callback,
                        0,
                        scene_key,
                        active_script_key,
                        controlled_role,
                        longkui_ghost,
                        (),
                    ))
        pending.append((
            frame_script_key,
            procedure_id,
            next_index,
            scene_key,
            active_script_key,
            controlled_role,
            longkui_ghost,
            call_stack,
        ))
    return tuple(sorted(requirements))


TREASURE_STATE_BITS = 512
TreasureStateKey = tuple[str, str, int]


def scene_treasure_state_key(
    scene_name: str, subscene: str, object_id: int
) -> TreasureStateKey:
    if not scene_name or not subscene:
        raise ValueError("treasure scene and subscene must not be empty")
    if not 0 <= object_id <= 0xFF:
        raise ValueError("treasure object ID does not fit u8")
    return (scene_name.upper(), subscene.lower(), object_id)


def scene_treasure_state_index(
    scene_name: str, subscene: str, object_id: int
) -> int:
    scene_name, subscene, object_id = scene_treasure_state_key(
        scene_name, subscene, object_id
    )
    scene_key = 2166136261
    for value in (scene_name, "/", subscene):
        for byte in value.encode("ascii"):
            scene_key ^= byte
            scene_key = (scene_key * 16777619) & 0xFFFFFFFF
    return (
        scene_key ^ (scene_key >> 28) ^ (object_id * 255)
    ) & (TREASURE_STATE_BITS - 1)


def allocate_treasure_state_slots(
    keys: Iterable[TreasureStateKey],
) -> dict[TreasureStateKey, int]:
    canonical_keys = sorted({
        scene_treasure_state_key(*key) for key in keys
    })
    if len(canonical_keys) > TREASURE_STATE_BITS:
        raise ValueError(
            f"{len(canonical_keys)} treasures exceed "
            f"{TREASURE_STATE_BITS} persistent state bits"
        )
    slots: dict[TreasureStateKey, int] = {}
    occupied: set[int] = set()
    for key in canonical_keys:
        slot = scene_treasure_state_index(*key)
        for _ in range(TREASURE_STATE_BITS):
            if slot not in occupied:
                break
            slot = (slot + 1) & (TREASURE_STATE_BITS - 1)
        else:
            raise ValueError("treasure state slots are exhausted")
        slots[key] = slot
        occupied.add(slot)
    return slots


def collect_treasure_state_slots(
    scene_directory: Path, decoder: LzoDecoder
) -> dict[TreasureStateKey, int]:
    keys: list[TreasureStateKey] = []
    pickup_keys: list[TreasureStateKey] = []
    encounter_keys: list[TreasureStateKey] = []
    archive_paths = sorted(
        scene_directory.glob("*.cpk"),
        key=lambda path: path.name.lower(),
    )
    if not archive_paths:
        raise FileNotFoundError(
            f"PAL3 scene archives not found in {scene_directory}"
        )
    for archive_path in archive_paths:
        archive = CpkArchive(archive_path, decoder)
        scene_name = archive_path.stem.upper()
        scn_paths = sorted(
            path for path, entry in archive.entries.items()
            if path.endswith(".scn") and entry.flags & CPK_IS_FILE
        )
        for scn_path in scn_paths:
            subscene = PurePosixPath(scn_path).stem
            scene = read_scn(archive.read(scn_path))
            keys.extend(
                scene_treasure_state_key(
                    scene_name, subscene, int(node.index)
                )
                for node in scene.nodes
                if node.node_type == 41
            )
            pickup_keys.extend(scene_treasure_state_key(
                scene_name, subscene, int(node.index))
                for node in scene.nodes if node.node_type in (24, 26))
            encounter_keys.extend(scene_treasure_state_key(
                scene_name, subscene + "!roles", int(role.index))
                for role in scene.roles if role.flags == 2 and any(role.monster_ids))
    slots = allocate_treasure_state_slots(keys)
    # Preserve every legacy chest bit. New collectible and encounter catalogs
    # use independent 1024-bit save fields and never reshuffle chest slots.
    for catalog, base in ((pickup_keys, 512), (encounter_keys, 1536)):
        catalog = sorted(set(catalog))
        if len(catalog) > 1024:
            raise ValueError("scene progression catalog exceeds 1024 entries")
        slots.update((key, base + index) for index, key in enumerate(catalog))
    return slots


def prepare_scene_treasures(
    scene_name: str,
    subscene: str,
    scene: ScnFile,
    state_slots: dict[TreasureStateKey, int] | None = None,
    occupied_slots: dict[int, str] | None = None,
) -> ScnFile:
    nodes = []
    for node in scene.nodes:
        if node.node_type in (24, 26):
            key = scene_treasure_state_key(scene_name, subscene, int(node.index))
            slot = (state_slots[key] - 512 + 1) if state_slots else 0
            nodes.append(replace(node, persistent_slot=slot))
            continue
        if node.node_type != 41:
            nodes.append(node)
            continue
        key = scene_treasure_state_key(
            scene_name, subscene, int(node.index)
        )
        if state_slots is None:
            state_index = scene_treasure_state_index(*key)
        else:
            try:
                state_index = state_slots[key]
            except KeyError as error:
                raise ValueError(
                    f"treasure {key[0]}/{key[1]}:{key[2]} "
                    "is missing from the persistent-state catalog"
                ) from error
        owner = f"{scene_name}/{subscene}:{node.index}"
        if occupied_slots is not None:
            previous = occupied_slots.get(state_index)
            if previous is not None and previous != owner:
                raise ValueError(
                    f"treasure state collision {state_index}: "
                    f"{previous} and {owner}"
                )
            occupied_slots[state_index] = owner
        parameters = list(node.parameters)
        parameters[5] = state_index + 1
        nodes.append(node if tuple(parameters) == node.parameters else replace(
            node, parameters=tuple(parameters)
        ))
    roles = tuple(replace(role, persistent_slot=(state_slots[
        scene_treasure_state_key(scene_name, subscene + "!roles", role.index)
    ] - 1536 + 1)) if state_slots and role.flags == 2 and any(role.monster_ids)
        else role for role in scene.roles)
    roles = tuple(replace(role, action_name=ACTOR_INITIAL_ACTION_REPAIRS[
        (role.name.casefold(), role.action_name.upper())])
        if (role.name.casefold(), role.action_name.upper()) in ACTOR_INITIAL_ACTION_REPAIRS
        else role for role in roles)
    return replace(scene, nodes=tuple(nodes), roles=roles)


def scene_object_animation_requirements(
    scene: ScnFile,
    program: object,
    procedure_ids: Iterable[int] | None = None,
) -> tuple[int, ...]:
    # Type 23 switches/gates play their authored CVD in either direction;
    # type 41 treasures play it once when opened.  OpenDoor can target other
    # object types, so retain the script-driven additions below as well.
    object_ids = {
        int(node.index)
        for node in scene.nodes
        if node.node_type in (23, 41)
    }
    selected_ids = (
        None if procedure_ids is None else set(procedure_ids)
    )
    for procedure in program.procedures:
        if selected_ids is not None and (
            procedure.source.proc_id not in selected_ids
        ):
            continue
        for instruction in procedure.instructions:
            if instruction.opcode != 87:
                continue
            object_id = int(instruction.operands[0])
            if not 0 <= object_id <= 0xFF:
                raise ValueError(
                    f"OpenDoor object ID does not fit u8: {object_id}"
                )
            object_ids.add(object_id)
    return tuple(sorted(object_ids))


def scene_light_path(
    map_archive: CpkArchive, scene_base: str
) -> str:
    directory = scene_base.strip("/").lower()
    expected = f"{directory}/{directory}.lgt"
    entry = map_archive.entries.get(expected)
    if entry is not None and entry.flags & CPK_IS_FILE:
        return expected
    prefix = f"{directory}/"
    matches = sorted(
        path
        for path, candidate in map_archive.entries.items()
        if path.startswith(prefix)
        and "/" not in path[len(prefix):]
        and path.endswith(".lgt")
        and candidate.flags & CPK_IS_FILE
    )
    if len(matches) != 1:
        raise FileNotFoundError(
            f"{expected} has {len(matches)} light-file matches: "
            f"{matches}"
        )
    return matches[0]


def scene_map_directory(
    map_archive: CpkArchive, scene_base: str
) -> str:
    """Resolve the retail map directory, including Q01's /1 layout."""
    base = scene_base.strip("/").lower()
    for directory in (base, f"{base}/1"):
        entry = map_archive.entries.get(f"{directory}/{base}.pol")
        if entry is not None and entry.flags & CPK_IS_FILE:
            return directory
    raise FileNotFoundError(
        f"{base}/{base}.pol has no direct or nested map directory"
    )


def write_atomic(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_bytes(data)
    temporary.replace(path)


def remove_incremental_actor_requirement_reports(
    report_output: Path,
) -> None:
    """Remove chapter reports superseded by one global full-tree report."""
    report_root = report_output.resolve()
    global_name = "scene-legacy-actor-requirements.txt"
    for path in report_root.glob("*-actor-requirements.txt"):
        if path.name != global_name:
            path.unlink()


def write_actor_requirement_report(
    path: Path,
    legacy_requirements: Iterable[tuple[str, str]],
    unavailable_requirements: Iterable[tuple[str, str]],
    missing_pack_requirements: Iterable[tuple[str, str]],
    form_alternate_requirements: Iterable[tuple[str, str]],
    retail_noop_requirements: Iterable[tuple[str, str]],
    optional_hidden_requirements: Iterable[tuple[str, str]],
    ambiguous_requirements: Iterable[tuple[str, str]],
) -> None:
    lines = [
        "# Scene actor requirements not stored as MV3",
        "# role action source_format pack_status",
    ]
    lines.extend(
        f"{role_id} {action} MSH+MOV PACKED"
        for role_id, action in sorted(legacy_requirements)
    )
    lines.extend(
        f"{role_id} {action} MISSING UNAVAILABLE"
        for role_id, action in sorted(unavailable_requirements)
    )
    lines.extend(
        f"{role_id} {action} CONVERTIBLE MISSING-PACK"
        for role_id, action in sorted(missing_pack_requirements)
    )
    lines.extend(
        f"{role_id} {action} OTHER-FORM FORM-ALTERNATE-SKIPPED"
        for role_id, action in sorted(form_alternate_requirements)
    )
    lines.extend(
        f"{role_id} {action} RETAIL-NO-SOURCE RETAIL-NOOP-SKIPPED"
        for role_id, action in sorted(retail_noop_requirements)
    )
    lines.extend(
        f"{role_id} {action} SCN-HIDDEN OPTIONAL-SKIPPED"
        for role_id, action in sorted(optional_hidden_requirements)
    )
    lines.extend(
        f"{role_id} {action} SCE-INFERRED AMBIGUOUS-SKIPPED"
        for role_id, action in sorted(ambiguous_requirements)
    )
    write_atomic(path, ("\n".join(lines) + "\n").encode("utf-8"))


def refresh_actor_requirement_report(
    install: Path,
    decoder: LzoDecoder,
    output: Path,
    report_output: Path,
) -> None:
    """Regenerate the global actor report without touching generated assets."""
    base_path = install / "basedata" / "basedata.cpk"
    if not base_path.is_file():
        raise FileNotFoundError("licensed PAL3 basedata.cpk is missing")
    base_archive = CpkArchive(base_path, decoder)
    manifest_path = output.resolve() / "manifest.p3m"
    if not manifest_path.is_file():
        raise FileNotFoundError("generated PAL3 manifest.p3m is missing")
    packed_actor_keys = {
        (actor_id, action.upper())
        for actor_id, action, _path, _flags, _vertices in
        decode_manifest_actor_entries(manifest_path.read_bytes())
    }
    baseline_requirements: set[tuple[str, str]] = set()
    required_baseline_requirements: set[tuple[str, str]] = set()
    script_requirements: set[tuple[str, str]] = set()
    for scene_name, subscenes in SCENE_SUBSCENES.items():
        archive_path = install / "scene" / f"{scene_name}.cpk"
        if not archive_path.is_file():
            raise FileNotFoundError(archive_path)
        archive = CpkArchive(archive_path, decoder)
        program = decode_sce(read_sce(archive.read(
            f"{scene_name.lower()}.sce"
        )))
        for subscene in subscenes:
            scene = read_scn(archive.read(f"{subscene}.scn"))
            baseline_requirements.update(scene_actor_requirements(scene))
            required_baseline_requirements.update(
                scene_actor_requirements(
                    scene, include_hidden_actions=False
                )
            )
            script_requirements.update(
                scene_script_actor_requirements(scene, program)
            )

    legacy: list[tuple[str, str]] = []
    unavailable: list[tuple[str, str]] = []
    missing_pack: list[tuple[str, str]] = []
    form_alternate: list[tuple[str, str]] = []
    retail_noop: list[tuple[str, str]] = []
    hidden_optional: list[tuple[str, str]] = []
    ambiguous: list[tuple[str, str]] = []
    for requirement in sorted(
        baseline_requirements | script_requirements
    ):
        role_id, action = requirement
        if (actor_runtime_id(role_id), action.upper()) == (101, "J01"):
            continue
        mv3_path = f"role/{role_id}/{action}.mv3".casefold()
        actor_key = (actor_runtime_id(role_id), action.upper())
        packed = actor_key in packed_actor_keys
        if mv3_path in base_archive.entries and packed:
            continue
        msh_path = f"role/{role_id}/{role_id}.msh".casefold()
        mov_path = f"role/{role_id}/{action}.mov".casefold()
        texture_path = f"role/{role_id}/{role_id}.tga".casefold()
        has_legacy_source = all(
            source in base_archive.entries
            for source in (msh_path, mov_path, texture_path)
        )
        if has_legacy_source and packed:
            legacy.append(requirement)
            continue
        if known_retail_actor_noop(requirement):
            retail_noop.append(requirement)
            continue
        alternate = actor_alternate_form_requirement(
            base_archive.entries, requirement
        )
        if alternate is not None and alternate in script_requirements:
            form_alternate.append(requirement)
            continue
        status = classify_missing_actor_requirement(
            requirement,
            baseline_requirements,
            required_baseline_requirements,
            script_requirements,
        )
        if status == "required":
            if mv3_path in base_archive.entries or has_legacy_source:
                missing_pack.append(requirement)
            else:
                unavailable.append(requirement)
        elif status == "ambiguous":
            ambiguous.append(requirement)
        else:
            hidden_optional.append(requirement)
    report_path = (
        report_output.resolve()
        / "scene-legacy-actor-requirements.txt"
    )
    remove_incremental_actor_requirement_reports(report_output)
    write_actor_requirement_report(
        report_path,
        legacy,
        unavailable,
        missing_pack,
        form_alternate,
        retail_noop,
        hidden_optional,
        ambiguous,
    )
    print(
        "Actor requirements: "
        f"legacy={len(legacy)}, unavailable={len(unavailable)}, "
        f"missing_pack={len(missing_pack)}, "
        f"form_alternate={len(form_alternate)}, "
        f"retail_noop={len(retail_noop)}, "
        f"hidden_optional={len(hidden_optional)}, "
        f"ambiguous={len(ambiguous)}, report={report_path}"
    )


def script_string_operands(
    program: object, opcode: int
) -> tuple[str, ...]:
    values: set[str] = set()
    for procedure in program.procedures:
        for instruction in procedure.instructions:
            if (
                instruction.opcode == opcode
                and instruction.operands
                and isinstance(instruction.operands[0], str)
            ):
                values.add(instruction.operands[0])
    return tuple(sorted(values, key=str.lower))


def script_avatar_names(program: object) -> tuple[str, ...]:
    values: set[str] = set()
    for procedure in program.procedures:
        for instruction in procedure.instructions:
            if (
                instruction.opcode == 67
                and len(instruction.operands) >= 2
                and isinstance(instruction.operands[1], str)
            ):
                name = instruction.operands[1]
                if name.upper() in KNOWN_RETAIL_AVATAR_NOOPS:
                    continue
                if (
                    not 4 <= len(name) <= 15
                    or not name.isascii()
                    or not name.isalnum()
                    or not (
                        name[:3].isdigit()
                        or (
                            name[0].lower() == "b"
                            and name[1:3].isdigit()
                        )
                    )
                ):
                    raise ValueError(
                        f"unsafe PAL3 avatar name {name!r}"
                    )
                values.add(name)
    return tuple(sorted(values, key=str.lower))


def portrait_source_path(
    base_archive: CpkArchive, avatar_name: str
) -> str:
    normalized = avatar_name.lower()
    expected = f"role/{normalized[:3]}/{normalized}.tga"
    if expected in base_archive.entries:
        return expected
    suffix = f"/{normalized}.tga"
    matches = sorted(
        path
        for path, entry in base_archive.entries.items()
        if path.endswith(suffix) and entry.flags & 1
    )
    if len(matches) != 1:
        raise FileNotFoundError(
            f"PAL3 avatar {avatar_name!r} has "
            f"{len(matches)} source matches: {matches}"
        )
    return matches[0]


def build_scene_subscene(
    scene_name: str,
    scene_archive: CpkArchive,
    base_archive: CpkArchive,
    program: object,
    subscene: str,
    map_archive: CpkArchive | None = None,
    treasure_state_slots: dict[TreasureStateKey, int] | None = None,
    occupied_treasure_slots: dict[int, str] | None = None,
    scope_script_dependencies: bool = False,
) -> dict[str, object]:
    digest = hashlib.sha256()
    ski_path: tuple[tuple[int, int, int], ...] = ()
    ski_source_path_count = 0
    ski_rewards: tuple[int, ...] = ()
    scn_data = scene_archive.read(f"{subscene}.scn")
    scn_file = prepare_scene_treasures(
        scene_name,
        subscene,
        read_scn(scn_data),
        treasure_state_slots,
        occupied_treasure_slots,
    )
    scn_file = apply_scene_procedure_aliases(
        scene_name,
        subscene,
        scn_file,
        {
            procedure.source.proc_id
            for procedure in program.procedures
        },
    )
    scn_file, role_template_sources = apply_scene_role_template_aliases(
        scene_name,
        subscene,
        scn_file,
        scene_archive,
        program,
    )
    procedure_ids = (
        scene_reachable_procedure_ids(
            scene_name, subscene, scn_file, program
        )
        if scope_script_dependencies else None
    )
    scene_base = scn_file.scene_base_name.lower()
    if map_archive is None:
        map_archive = scene_archive
    map_directory = scene_map_directory(map_archive, scene_base)
    (
        triangles,
        textures,
        texture_names,
        sectors,
        static_pol_instances,
        static_cvd_instances,
        object_animations,
    ) = build_world_map(
        map_archive,
        digest,
        scn_file.nodes,
        base_archive,
        subscene=subscene,
        map_directory=map_directory,
        map_name=scene_base,
        animated_object_ids=scene_object_animation_requirements(
            scn_file, program, procedure_ids
        ),
    )
    nav_data = map_archive.read(
        f"{scene_base}/{scene_base}.nav"
    )
    digest.update(nav_data)
    nav_file = read_nav(nav_data)
    lgt_data = map_archive.read(
        scene_light_path(map_archive, map_directory)
    )
    digest.update(lgt_data)
    lgt_file = read_lgt(lgt_data)
    if scene_name.upper() == "M22" and subscene == "6":
        ski_path_data = base_archive.read("skee_path.ase")
        ski_reward_data = base_archive.read(
            "subgame/skee/skee_sav.sv"
        )
        digest.update(ski_path_data)
        digest.update(ski_reward_data)
        ski_source_path = parse_ski_path_ase(ski_path_data)
        ski_source_path_count = len(ski_source_path)
        ski_path = resample_ski_path(ski_source_path)
        ski_rewards = parse_ski_rewards(ski_reward_data)
    digest.update(scn_data)
    for role_template_path, role_template_data in role_template_sources:
        digest.update(b"role-template\0")
        digest.update(role_template_path.encode("ascii"))
        digest.update(b"\0")
        digest.update(role_template_data)
    pack = encode_scene_pack(
        triangles,
        textures,
        len(texture_names),
        nav_file.layers,
        sectors,
        scn_file,
        lgt_file,
        digest.digest(),
        object_animations=object_animations,
        ski_path=ski_path,
        ski_rewards=ski_rewards,
    )
    return {
        "subscene": subscene,
        "pack": pack,
        "triangle_count": len(triangles),
        "texture_count": len(texture_names),
        "sector_count": len(sectors),
        "nav_layer_count": len(nav_file.layers),
        "role_count": len(scn_file.roles),
        "node_count": len(scn_file.nodes),
        "light_count": len(lgt_file.lights),
        "static_pol_instances": static_pol_instances,
        "static_cvd_instances": static_cvd_instances,
        "object_animation_count": len(object_animations),
        "ski_source_path_count": ski_source_path_count,
        "ski_path_count": len(ski_path),
        "ski_rewards": ski_rewards,
        "actor_clips": scene_actor_requirements(scn_file),
        "required_actor_clips": scene_actor_requirements(
            scn_file, include_hidden_actions=False
        ),
        "script_actor_clips": scene_script_actor_requirements(
            scn_file, program, procedure_ids
        ),
        "script_procedure_count": (
            len(procedure_ids)
            if procedure_ids is not None
            else len(program.procedures)
        ),
    }


def build_combat_scene(
    base_archive: CpkArchive, scene_name: str
) -> dict[str, object]:
    normalized = scene_name.lower()
    if (
        not normalized
        or not normalized.isascii()
        or not normalized.isalnum()
    ):
        raise ValueError(f"invalid PAL3 combat scene {scene_name!r}")
    digest = hashlib.sha256()
    (
        triangles,
        textures,
        texture_names,
        sectors,
        _static_pol_instances,
        _static_cvd_instances,
        object_animations,
    ) = build_world_map(
        base_archive,
        digest,
        subscene=normalized,
        map_directory=f"cbscene/{normalized}",
        map_name=normalized,
        animated_object_ids=(),
    )
    lgt_data = base_archive.read(
        f"cbscene/{normalized}/{normalized}.lgt"
    )
    digest.update(lgt_data)
    lgt_file = read_lgt(lgt_data)
    nav_layer = NavLayer(
        min_coord=(-1024.0, 0.0, -1024.0),
        max_coord=(1024.0, 0.0, 1024.0),
        width=1,
        height=1,
        cells=(NavCell(height=0.0, distance_to_border=1),),
    )
    scn_file = ScnFile(
        cpk_name="basedata.cpk",
        scene_name=scene_name.upper(),
        scene_base_name=scene_name.upper(),
        global_scene_index=0,
        is_night=False,
        skybox_id=0,
        roles=(),
        nodes=(),
    )
    pack = encode_scene_pack(
        triangles,
        textures,
        len(texture_names),
        (nav_layer,),
        sectors,
        scn_file,
        lgt_file,
        digest.digest(),
        object_animations=object_animations,
    )
    return {
        "name": scene_name.upper(),
        "pack": pack,
        "triangle_count": len(triangles),
        "texture_count": len(texture_names),
        "sector_count": len(sectors),
        "light_count": len(lgt_file.lights),
        "object_animation_count": len(object_animations),
    }


def build_combat_data_pack(
    base_archive: CpkArchive,
) -> CombatDataBuild:
    """Build the complete data-only combat pack from licensed sources."""
    gdb_data = base_archive.read("cbdata/pal3_softstar.gdb")
    monster_attrib_data = base_archive.read("cbdata/monster.attrib")
    combat_config_data = base_archive.read("datascript/combat.ini")
    combat_scene_config_data = base_archive.read(
        "datascript/combatscn.txt"
    )
    effect_link_data = base_archive.read("cbdata/efflinker.dat")
    flex_effect_data = base_archive.read("cbdata/flexeff.data")
    effect_links = read_effect_links(effect_link_data)
    flex_effects = read_flex_effect_database(flex_effect_data)
    effect_group_timings = {
        group.index: group.timing
        for group in flex_effects.groups
        if group.tasks
    }
    effect_visuals = build_supported_effect_visuals(
        flex_effects, base_archive.read
    )
    combat_database = read_combat_database(gdb_data)
    combat_database = replace(
        combat_database,
        actors=merge_monster_skill_loadouts(
            combat_database.actors,
            read_monster_skill_loadouts(monster_attrib_data),
        ),
    )
    for actor_id, model_id in SUMMON_MONSTERS:
        actor = combat_database.actors.get(actor_id)
        if actor is None or actor.model_id.casefold() != model_id:
            raise ValueError(
                f"summon monster {actor_id} does not use licensed "
                f"model {model_id}"
            )
    for actor in combat_database.actors.values():
        for skill_id in actor.skill_ids:
            if skill_id and skill_id not in combat_database.skills:
                raise ValueError(
                    f"combat actor {actor.actor_id} references missing "
                    f"skill {skill_id}"
                )
    combat_formation = read_combat_formation(combat_config_data)
    combat_level_experience = read_combat_level_experience(
        combat_config_data
    )
    combat_scene_elements = read_combat_scene_elements(
        combat_scene_config_data
    )
    combat_scene_element = combat_scene_elements.get("z08")
    if combat_scene_element is None:
        raise ValueError(
            "combatscn.txt has no five-element entry for Z08"
        )
    game_items = tuple(combat_database.items.values())
    combat_source = hashlib.sha256()
    combat_source.update(b"cbdata/pal3_softstar.gdb\0")
    combat_source.update(gdb_data)
    combat_source.update(b"cbdata/monster.attrib\0")
    combat_source.update(monster_attrib_data)
    combat_source.update(b"datascript/combat.ini\0")
    combat_source.update(combat_config_data)
    combat_source.update(b"datascript/combatscn.txt\0")
    combat_source.update(combat_scene_config_data)
    combat_source.update(b"cbdata/efflinker.dat\0")
    combat_source.update(effect_link_data)
    combat_source.update(b"cbdata/flexeff.data\0")
    combat_source.update(flex_effect_data)
    for path, source in effect_visuals.sources:
        combat_source.update(path.encode("utf-8") + b"\0")
        combat_source.update(source)
    combat_source.update(b"verified effect-group SFX mapping\0")
    for group_id, name in sorted(EFFECT_GROUP_SFX_NAMES.items()):
        combat_source.update(group_id.to_bytes(4, "little"))
        combat_source.update(name.encode("ascii") + b"\0")
    combat_pack = encode_combat_pack(
        combat_database.actors.values(),
        combat_source.digest(),
        formation=combat_formation,
        scene_element=combat_scene_element,
        level_experience=combat_level_experience,
        skills=combat_database.skills.values(),
        items=game_items,
        effect_links=effect_links,
        effect_sfx_names=EFFECT_GROUP_SFX_NAMES,
        effect_group_timings=effect_group_timings,
        effect_visuals=effect_visuals,
    )
    parse_pack(combat_pack)
    return CombatDataBuild(
        database=combat_database,
        game_items=game_items,
        pack=combat_pack,
        effect_visual_group_count=len(effect_visuals.groups),
        effect_visual_object_count=sum(
            len(group.objects) for group in effect_visuals.groups
        ),
    )


def build_incremental_ski_assets(
    install: Path,
    decoder: LzoDecoder,
    output: Path,
    ffmpeg: Path | None = None,
) -> None:
    """Rebuild the complete skiing dependency set without all PAL3 scenes."""
    base_path = install / "basedata" / "basedata.cpk"
    scene_path = install / "scene" / "M22.cpk"
    output = output.resolve()
    manifest_path = output / "manifest.p3m"
    if not base_path.is_file() or not scene_path.is_file():
        raise FileNotFoundError("licensed M22 skiing sources are missing")
    if not manifest_path.is_file():
        raise FileNotFoundError(
            "--ski-only requires an existing manifest.p3m"
        )
    base_archive = CpkArchive(base_path, decoder)
    scene_archive = CpkArchive(scene_path, decoder)
    manifest_data = manifest_path.read_bytes()
    existing_paths = validated_manifest_paths(output, manifest_data)
    sce_data = scene_archive.read("m22.sce")
    program = apply_script_scene_aliases(
        "M22", decode_sce(read_sce(sce_data))
    )
    callback_instructions = tuple(
        instruction
        for procedure in program.procedures
        if procedure.source.proc_id in (1003, 1004, 1005)
        for instruction in procedure.instructions
    )
    scene_build = build_scene_subscene(
        "M22", scene_archive, base_archive, program, "6"
    )
    generated = [
        ManifestInput(
            ENTRY_SCENE,
            "scene/M22_6.p3s",
            scene_build["pack"],
        )
    ]
    script_actions = {
        requirement
        for subscene in ("2", "3", "6")
        for requirement in scene_script_actor_requirements(
            read_scn(scene_archive.read(f"{subscene}.scn")),
            program,
        )
    }
    required_actor_keys = {
        (actor_runtime_id(role_id), action.upper())
        for role_id, action in script_actions
    }
    all_existing_actor_keys = {
        (actor_id, action.upper())
        for actor_id, action, path, _flags, _vertices in
        decode_manifest_actor_entries(manifest_data)
        if path.lower() in existing_paths
    }
    existing_actor_keys = {
        actor_key for actor_key in all_existing_actor_keys
        if actor_key in required_actor_keys
    }
    added_script_actions = []
    for role_id, action in sorted(script_actions):
        actor_id = actor_runtime_id(role_id)
        if (actor_id, action.upper()) in existing_actor_keys:
            continue
        digest = hashlib.sha256()
        mv3_path = f"role/{role_id}/{action}.mv3".lower()
        msh_path = f"role/{role_id}/{role_id}.msh".lower()
        mov_path = f"role/{role_id}/{action}.mov".lower()
        texture_path = f"role/{role_id}/{role_id}.tga".lower()
        if mv3_path in base_archive.entries:
            frames, triangles, textures, duration_ticks = build_role_from_path(
                base_archive, digest, mv3_path
            )
        elif all(
            path in base_archive.entries
            for path in (msh_path, mov_path, texture_path)
        ):
            frames, triangles, textures, duration_ticks = (
                build_role_from_legacy_path(
                base_archive, digest, role_id, action
                )
            )
        else:
            continue
        actor_pack = encode_actor_pack(
            frames, triangles, textures, digest.digest(), duration_ticks
        )
        parse_pack(actor_pack)
        generated.append(ManifestInput(
            ENTRY_ACTOR,
            f"role/{role_id}_{action}.p3a",
            actor_pack,
            actor_id=actor_id,
            action=action,
            actor_vertex_count=len(frames[0]),
        ))
        added_script_actions.append(f"{role_id}/{action}")
    for actor_id, action, pack_path, pol_path in SKI_ACTOR_SPECS:
        digest = hashlib.sha256()
        frames, triangles, textures, duration_ticks = build_role_from_pol_path(
            base_archive, digest, pol_path
        )
        actor_pack = encode_actor_pack(
            frames, triangles, textures, digest.digest(), duration_ticks
        )
        parse_pack(actor_pack)
        generated.append(ManifestInput(
            ENTRY_ACTOR,
            pack_path,
            actor_pack,
            actor_id=actor_id,
            action=action,
            flags=ACTOR_FLAG_PRELOAD,
            actor_vertex_count=len(frames[0]),
        ))
    hud_pack = build_ui_image_pack(
        base_archive.read("subgame/skee/skeetimebk.tga"),
        max_width=128,
        max_height=128,
    )
    parse_pack(hud_pack)
    generated.append(ManifestInput(
        ENTRY_IMAGE, "ui/portrait/SKITIME.p3i", hud_pack
    ))
    for avatar_name in sorted({
        str(instruction.operands[1])
        for instruction in callback_instructions
        if instruction.opcode == 67
    }, key=str.lower):
        relative_path = f"ui/portrait/{avatar_name}.p3i"
        if relative_path.lower() in existing_paths:
            continue
        portrait_pack = build_ui_image_pack(
            base_archive.read(
                portrait_source_path(base_archive, avatar_name)
            )
        )
        parse_pack(portrait_pack)
        generated.append(ManifestInput(
            ENTRY_IMAGE, relative_path, portrait_pack
        ))
    for caption_name in sorted({
        str(instruction.operands[0])
        for instruction in callback_instructions
        if instruction.opcode == 86
    }, key=str.lower):
        relative_path = (
            f"ui/portrait/CAP{caption_name.upper()}.p3i"
        )
        if relative_path.lower() in existing_paths:
            continue
        caption_pack = build_ui_image_pack(
            base_archive.read(
                f"caption/{caption_name.lower()}.tga"
            ),
            max_width=320,
            max_height=240,
        )
        parse_pack(caption_pack)
        generated.append(ManifestInput(
            ENTRY_IMAGE, relative_path, caption_pack
        ))
    for sound_name in sorted({
        str(instruction.operands[0])
        for instruction in callback_instructions
        if instruction.opcode == 79
    }, key=str.lower):
        for asset_name, source_path in licensed_sfx_sources(
            install, sound_name
        ):
            relative_path = f"audio/sfx/{asset_name}.p3w"
            if relative_path.lower() in existing_paths:
                continue
            generated.append(ManifestInput(
                ENTRY_AUDIO,
                relative_path,
                encode_audio_pcm(decode_wave_pcm(source_path)),
            ))
    missing_music = sorted({
        str(instruction.operands[0])
        for instruction in callback_instructions
        if instruction.opcode == 133 and
        str(instruction.operands[0]).lower() != "none" and
        f"audio/music/{str(instruction.operands[0]).lower()}.p3w"
            not in existing_paths
    }, key=str.lower)
    if missing_music:
        music_archive = CpkArchive(
            install / "music" / "music.cpk", decoder
        )
        for music_name in missing_music:
            generated.append(ManifestInput(
                ENTRY_AUDIO,
                f"audio/music/{music_name.lower()}.p3w",
                encode_audio_pcm(
                    decode_mp3_pcm(
                        music_archive.read(
                            f"music/{music_name.lower()}.mp3"
                        ),
                        ffmpeg,
                    ),
                    loop=True,
                ),
            ))
    movie_names = sorted({
        str(instruction.operands[0])
        for instruction in callback_instructions
        if instruction.opcode == 115 and (
            f"movie/{str(instruction.operands[0]).lower()}.p3v"
                not in existing_paths or
            f"audio/movie/{str(instruction.operands[0]).lower()}.p3w"
                not in existing_paths
        )
    }, key=str.lower)
    if movie_names:
        movie_archive = CpkArchive(
            install / "movie" / "movie.cpk", decoder
        )
        ending_path = install / "movie" / "movie_end.cpk"
        ending_archive = (
            CpkArchive(ending_path, decoder)
            if ending_path.is_file() else None
        )
        for movie_name in movie_names:
            source_path = f"movie/{movie_name.lower()}.bik"
            if source_path in movie_archive.entries:
                source = movie_archive.read(source_path)
            elif (
                ending_archive is not None and
                source_path in ending_archive.entries
            ):
                source = ending_archive.read(source_path)
            else:
                raise FileNotFoundError(source_path)
            packed_movie = pack_named_bink_movie(
                source, movie_name, ffmpeg
            )
            generated.append(ManifestInput(
                ENTRY_MOVIE,
                f"movie/{movie_name.lower()}.p3v",
                packed_movie.video,
            ))
            generated.append(ManifestInput(
                ENTRY_AUDIO,
                f"audio/movie/{movie_name.lower()}.p3w",
                encode_audio_pcm(packed_movie.pcm),
            ))
    manifest = upsert_manifest_entries(
        manifest_data, generated
    )
    parse_pack(manifest, MAGIC_MANIFEST)
    for entry in generated:
        write_atomic(
            output / entry.relative_path,
            entry.data
            if entry.kind in (ENTRY_AUDIO, ENTRY_MOVIE)
            else encode_storage_blob(entry.data),
        )
    write_atomic(manifest_path, manifest)
    print(
        "Ski assets: "
        f"path={scene_build['ski_path_count']} points, "
        f"rewards={scene_build['ski_rewards']}, "
        f"files={len(generated)}, "
        "script_actions=" + (
            ",".join(added_script_actions)
            if added_script_actions else "current"
        )
    )


def build_incremental_scene_assets(
    install: Path,
    decoder: LzoDecoder,
    output: Path,
    scene_name: str,
    font: Path | None = None,
    ffmpeg: Path | None = None,
    report_output: Path | None = None,
) -> None:
    """Rebuild one configured chapter and merge it into an existing tree."""
    started = time.perf_counter()
    normalized_scene = scene_name.strip().upper()
    if normalized_scene not in SCENE_SUBSCENES:
        raise ValueError(
            f"--scene-only expects one of {','.join(SCENE_SUBSCENES)}; "
            f"got {scene_name!r}"
        )
    output = output.resolve()
    manifest_path = output / "manifest.p3m"
    font_relative_path = "ui/PAL3.p3f"
    font_output_path = output / font_relative_path
    base_path = install / "basedata" / "basedata.cpk"
    scene_path = install / "scene" / f"{normalized_scene}.cpk"
    if not base_path.is_file() or not scene_path.is_file():
        raise FileNotFoundError(
            f"licensed {normalized_scene} scene sources are missing"
        )
    if not manifest_path.is_file() or not font_output_path.is_file():
        raise FileNotFoundError(
            "--scene-only requires an existing manifest.p3m and ui/PAL3.p3f"
        )

    manifest_data = manifest_path.read_bytes()
    parse_pack(manifest_data, MAGIC_MANIFEST)
    existing_paths = validated_manifest_paths(output, manifest_data)
    base_archive = CpkArchive(base_path, decoder)
    scene_archive = CpkArchive(scene_path, decoder)
    sce_data = scene_archive.read(f"{normalized_scene.lower()}.sce")
    program = apply_script_scene_aliases(
        normalized_scene, decode_sce(read_sce(sce_data))
    )

    rest_paths = sorted({
        str(instruction.operands[0])
        for procedure in program.procedures
        for instruction in procedure.instructions
        if instruction.opcode == 119
    }, key=str.lower)
    shop_paths = sorted({
        str(instruction.operands[0])
        for procedure in program.procedures
        for instruction in procedure.instructions
        if instruction.opcode == 100
    }, key=str.lower)
    script_source = hashlib.sha256()
    script_source.update(b"sce\0")
    script_source.update(sce_data)
    rests: list[RestDefinition] = []
    for path in rest_paths:
        source = base_archive.read(path)
        script_source.update(path.lower().encode("utf-8"))
        script_source.update(b"\0")
        script_source.update(source)
        rests.append(parse_rest_definition(source, path))
    shops: list[ShopDefinition] = []
    for path in shop_paths:
        source = base_archive.read(path)
        script_source.update(path.lower().encode("utf-8"))
        script_source.update(b"\0")
        script_source.update(source)
        shops.append(parse_shop_definition(source, path))
    if shops:
        combat_database = build_combat_data_pack(base_archive).database
        for shop in shops:
            for item_id in shop.item_ids:
                item = combat_database.items.get(item_id)
                if item is None or item.price <= 0:
                    raise ValueError(
                        f"shop {shop.source_path} references invalid item "
                        f"{item_id}"
                    )
    script_pack = encode_script_pack(
        program,
        script_source.digest(),
        tuple(rests),
        tuple(shops),
    )
    parse_pack(script_pack)

    treasure_state_slots = collect_treasure_state_slots(
        install / "scene", decoder
    )
    occupied_treasure_slots: dict[int, str] = {}
    external_archives: dict[str, CpkArchive] = {}
    external_programs: dict[str, object] = {
        normalized_scene: program
    }
    available_procedures = {
        procedure.source.proc_id for procedure in program.procedures
    }
    scene_builds: list[dict[str, object]] = []
    script_entry_scenes: list[tuple[str, str, ScnFile]] = []

    def resolve_script_scene(
        target_scene: str, target_subscene: str
    ) -> ScnFile:
        archive_name = target_scene.upper()
        archive = (
            scene_archive
            if archive_name == normalized_scene
            else external_archives.get(archive_name)
        )
        if archive is None:
            archive_path = install / "scene" / f"{archive_name}.cpk"
            if not archive_path.is_file():
                raise FileNotFoundError(archive_path)
            archive = CpkArchive(archive_path, decoder)
            external_archives[archive_name] = archive
        target = read_scn(archive.read(f"{target_subscene}.scn"))
        target_program = resolve_script_program(target_scene)
        return apply_scene_procedure_aliases(
            target_scene,
            target_subscene,
            target,
            {
                procedure.source.proc_id
                for procedure in target_program.procedures
            },
        )

    def resolve_script_program(target_scene: str) -> object:
        archive_name = target_scene.upper()
        cached = external_programs.get(archive_name)
        if cached is not None:
            return cached
        archive = external_archives.get(archive_name)
        if archive is None:
            archive_path = install / "scene" / f"{archive_name}.cpk"
            if not archive_path.is_file():
                raise FileNotFoundError(archive_path)
            archive = CpkArchive(archive_path, decoder)
            external_archives[archive_name] = archive
        target_program = apply_script_scene_aliases(
            archive_name,
            decode_sce(read_sce(archive.read(
                f"{target_scene.lower()}.sce"
            ))),
        )
        external_programs[archive_name] = target_program
        return target_program

    for subscene in SCENE_SUBSCENES[normalized_scene]:
        scn_file = read_scn(scene_archive.read(f"{subscene}.scn"))
        scn_file = apply_scene_procedure_aliases(
            normalized_scene,
            subscene,
            scn_file,
            available_procedures,
        )
        script_entry_scenes.append((
            normalized_scene, subscene, scn_file
        ))
        map_scene_name = scn_file.cpk_name.upper()
        map_archive = scene_archive
        if map_scene_name != normalized_scene:
            map_archive = external_archives.get(map_scene_name)
            if map_archive is None:
                external_path = (
                    install / "scene" / f"{map_scene_name}.cpk"
                )
                if not external_path.is_file():
                    raise FileNotFoundError(
                        f"{normalized_scene}/{subscene} declares missing "
                        f"map archive {external_path}"
                    )
                map_archive = CpkArchive(external_path, decoder)
                external_archives[map_scene_name] = map_archive
        scene_builds.append(build_scene_subscene(
            normalized_scene,
            scene_archive,
            base_archive,
            program,
            subscene,
            map_archive,
            treasure_state_slots,
            occupied_treasure_slots,
            scope_script_dependencies=True,
        ))

    generated: list[ManifestInput] = [
        ManifestInput(
            ENTRY_SCENE,
            f"scene/{normalized_scene}_{build['subscene']}.p3s",
            build["pack"],
        )
        for build in scene_builds
    ]
    generated.append(ManifestInput(
        ENTRY_SCRIPT,
        f"script/{normalized_scene}.p3c",
        script_pack,
    ))

    baseline_requirements = {
        requirement
        for build in scene_builds
        for requirement in build["actor_clips"]
    }
    if normalized_scene == "M25":
        baseline_requirements.update(BOSS_TRANSFORM_ACTOR_CLIPS)
    required_baseline_requirements = {
        requirement
        for _scene_name, _subscene, scene in script_entry_scenes
        for requirement in scene_actor_requirements(
            scene, include_hidden_actions=False
        )
    }
    if normalized_scene == "M25":
        required_baseline_requirements.update(
            BOSS_TRANSFORM_ACTOR_CLIPS
        )
    script_requirements = set(flow_script_actor_requirements(
        script_entry_scenes,
        program,
        resolve_script_scene,
        resolve_script_program,
    ))
    required_actor_keys = {
        (actor_runtime_id(role_id), action.upper())
        for role_id, action in
        (baseline_requirements | script_requirements)
    }
    all_existing_actor_keys = {
        (actor_id, action.upper())
        for actor_id, action, path, _flags, _vertices in
        decode_manifest_actor_entries(manifest_data)
        if path.lower() in existing_paths
    }
    existing_actor_keys = {
        actor_key for actor_key in all_existing_actor_keys
        if actor_key in required_actor_keys
    }
    unavailable_requirements: list[tuple[str, str]] = []
    form_alternate_requirements: list[tuple[str, str]] = []
    retail_noop_requirements: list[tuple[str, str]] = []
    optional_hidden_requirements: list[tuple[str, str]] = []
    added_actor_clips: list[str] = []
    for role_id, action in sorted(
        baseline_requirements | script_requirements
    ):
        actor_id = actor_runtime_id(role_id)
        actor_key = (actor_id, action.upper())
        if actor_key in existing_actor_keys:
            continue
        digest = hashlib.sha256()
        mv3_path = f"role/{role_id}/{action}.mv3".lower()
        msh_path = f"role/{role_id}/{role_id}.msh".lower()
        mov_path = f"role/{role_id}/{action}.mov".lower()
        texture_path = f"role/{role_id}/{role_id}.tga".lower()
        if mv3_path in base_archive.entries:
            frames, triangles, textures, duration_ticks = build_role_from_path(
                base_archive, digest, mv3_path
            )
        elif all(
            path in base_archive.entries
            for path in (msh_path, mov_path, texture_path)
        ):
            frames, triangles, textures, duration_ticks = (
                build_role_from_legacy_path(
                base_archive, digest, role_id, action
                )
            )
        else:
            if known_retail_actor_noop((role_id, action)):
                retail_noop_requirements.append((role_id, action))
                continue
            if (
                (role_id, action) in script_requirements
                or (role_id, action) in required_baseline_requirements
            ):
                alternate = actor_alternate_form_requirement(
                    base_archive.entries, (role_id, action)
                )
                alternate_key = (
                    (
                        actor_runtime_id(alternate[0]),
                        alternate[1].upper(),
                    )
                    if alternate is not None else None
                )
                if (
                    (role_id, action) in script_requirements
                    and alternate is not None
                    and (
                        alternate in script_requirements
                        or alternate_key in all_existing_actor_keys
                    )
                ):
                    form_alternate_requirements.append((role_id, action))
                else:
                    unavailable_requirements.append((role_id, action))
            else:
                optional_hidden_requirements.append((role_id, action))
            continue
        actor_pack = encode_actor_pack(
            frames, triangles, textures, digest.digest(), duration_ticks
        )
        parse_pack(actor_pack)
        generated.append(ManifestInput(
            ENTRY_ACTOR,
            f"role/{role_id}_{action}.p3a",
            actor_pack,
            actor_id=actor_id,
            action=action,
            actor_vertex_count=len(frames[0]),
        ))
        existing_actor_keys.add(actor_key)
        added_actor_clips.append(f"{role_id}/{action}")

    def path_missing(relative_path: str) -> bool:
        return relative_path.lower() not in existing_paths and all(
            entry.relative_path.lower() != relative_path.lower()
            for entry in generated
        )

    added_portraits = 0
    for avatar_name in script_avatar_names(program):
        relative_path = f"ui/portrait/{avatar_name}.p3i"
        if not path_missing(relative_path):
            continue
        image_pack = build_ui_image_pack(base_archive.read(
            portrait_source_path(base_archive, avatar_name)
        ))
        parse_pack(image_pack)
        generated.append(ManifestInput(
            ENTRY_IMAGE, relative_path, image_pack
        ))
        added_portraits += 1
    for caption_name in script_string_operands(program, 86):
        if (
            not 1 <= len(caption_name) <= 12
            or not caption_name.isascii()
            or not caption_name.isalnum()
        ):
            raise ValueError(
                f"unsafe PAL3 caption name {caption_name!r}"
            )
        relative_path = (
            f"ui/portrait/CAP{caption_name.upper()}.p3i"
        )
        if not path_missing(relative_path):
            continue
        image_pack = build_ui_image_pack(
            base_archive.read(f"caption/{caption_name.lower()}.tga"),
            max_width=320,
            max_height=240,
        )
        parse_pack(image_pack)
        generated.append(ManifestInput(
            ENTRY_IMAGE, relative_path, image_pack
        ))
    for sound_name in script_string_operands(program, 79):
        for asset_name, source_path in licensed_sfx_sources(
            install, sound_name
        ):
            relative_path = f"audio/sfx/{asset_name}.p3w"
            if not path_missing(relative_path):
                continue
            generated.append(ManifestInput(
                ENTRY_AUDIO,
                relative_path,
                encode_audio_pcm(decode_wave_pcm(source_path)),
            ))
    missing_music = sorted({
        name
        for name in script_string_operands(program, 133)
        if name.lower() != "none"
        and path_missing(f"audio/music/{name.lower()}.p3w")
    }, key=str.lower)
    if missing_music:
        music_archive = CpkArchive(
            install / "music" / "music.cpk", decoder
        )
        for music_name in missing_music:
            generated.append(ManifestInput(
                ENTRY_AUDIO,
                f"audio/music/{music_name.lower()}.p3w",
                encode_audio_pcm(
                    decode_mp3_pcm(
                        music_archive.read(
                            f"music/{music_name.lower()}.mp3"
                        ),
                        ffmpeg,
                    ),
                    loop=True,
                ),
            ))
    movie_names = sorted({
        name
        for name in script_string_operands(program, 115)
        if (
            path_missing(f"movie/{name.lower()}.p3v")
            or path_missing(f"audio/movie/{name.lower()}.p3w")
            or movie_pack_needs_refresh(
                output / "movie" / f"{name.lower()}.p3v"
            )
        )
    }, key=str.lower)
    if movie_names:
        movie_archive = CpkArchive(
            install / "movie" / "movie.cpk", decoder
        )
        ending_path = install / "movie" / "movie_end.cpk"
        ending_archive = (
            CpkArchive(ending_path, decoder)
            if ending_path.is_file() else None
        )
        for movie_name in movie_names:
            source_path = f"movie/{movie_name.lower()}.bik"
            if source_path in movie_archive.entries:
                source = movie_archive.read(source_path)
            elif (
                ending_archive is not None
                and source_path in ending_archive.entries
            ):
                source = ending_archive.read(source_path)
            else:
                raise FileNotFoundError(source_path)
            movie = pack_named_bink_movie(
                source, movie_name, ffmpeg
            )
            generated.append(ManifestInput(
                ENTRY_MOVIE,
                f"movie/{movie_name.lower()}.p3v",
                movie.video,
            ))
            generated.append(ManifestInput(
                ENTRY_AUDIO,
                f"audio/movie/{movie_name.lower()}.p3w",
                encode_audio_pcm(movie.pcm),
            ))

    rest_texts = (
        text
        for rest in rests
        for text in (
            rest.npc_name,
            rest.prompt,
            rest.enough,
            rest.not_enough,
            rest.end,
        )
    )
    shop_texts = (
        text
        for shop in shops
        for text in (
            shop.merchant_name,
            shop.begin_talk,
            shop.entry_buy,
            shop.entry_sale,
            shop.normal_accept,
            shop.normal_cancel,
            shop.no_money,
            shop.leave,
        )
    )
    addition_font = build_font_pack_for_programs(
        (program,),
        locate_font(font),
        extra_texts=(*rest_texts, *shop_texts),
    )
    current_font = decode_storage_blob(font_output_path.read_bytes())
    merged_font = merge_font_packs(current_font, addition_font)
    parse_pack(merged_font)
    if merged_font != current_font:
        generated.append(ManifestInput(
            ENTRY_FONT, font_relative_path, merged_font
        ))

    manifest = upsert_manifest_entries(manifest_data, generated)
    parse_pack(manifest, MAGIC_MANIFEST)
    for entry in generated:
        write_atomic(
            output / entry.relative_path,
            entry.data
            if entry.kind in (ENTRY_AUDIO, ENTRY_MOVIE)
            else encode_storage_blob(entry.data),
        )
    write_atomic(manifest_path, manifest)

    if report_output:
        report_root = report_output.resolve()
        write_coverage_report(
            report_root / f"{normalized_scene}-sce-coverage.json",
            build_coverage_report(
                program,
                source_name=(
                    f"scene/{normalized_scene}.cpk:"
                    f"{normalized_scene.lower()}.sce"
                ),
                source_sha256=hashlib.sha256(sce_data).hexdigest(),
            ),
        )
        actor_report = [
            "# Incremental scene actor requirements",
            "# role action status",
             *(
                 f"{role_id} {action} UNAVAILABLE"
                 for role_id, action in unavailable_requirements
             ),
            *(
                f"{role_id} {action} OTHER-FORM FORM-ALTERNATE-SKIPPED"
                for role_id, action in form_alternate_requirements
            ),
            *(
                f"{role_id} {action} RETAIL-NO-SOURCE RETAIL-NOOP-SKIPPED"
                for role_id, action in retail_noop_requirements
            ),
            *(
                f"{role_id} {action} SCN-HIDDEN OPTIONAL-SKIPPED"
                for role_id, action in optional_hidden_requirements
            ),
        ]
        write_atomic(
            report_root / (
                f"{normalized_scene}-actor-requirements.txt"
            ),
            ("\n".join(actor_report) + "\n").encode("utf-8"),
        )
    elapsed = time.perf_counter() - started
    print(
        f"Scene {normalized_scene}: "
        f"subscenes={len(scene_builds)}, "
        f"triangles={sum(int(build['triangle_count']) for build in scene_builds)}, "
        f"actors={len(added_actor_clips)}, "
        f"portraits={added_portraits}, "
        f"unavailable={len(unavailable_requirements)}, "
        f"form_alternate={len(form_alternate_requirements)}, "
        f"retail_noop={len(retail_noop_requirements)}, "
        f"hidden_optional={len(optional_hidden_requirements)}, "
        f"files={len(generated)}, elapsed={elapsed:.1f}s"
    )


def build_incremental_audio_assets(
    install: Path,
    decoder: LzoDecoder,
    output: Path,
    ffmpeg: Path | None = None,
) -> None:
    """Rebuild licensed P3W streams without converting scene geometry."""
    started = time.perf_counter()
    output = output.resolve()
    manifest_path = output / "manifest.p3m"
    if not manifest_path.is_file():
        raise FileNotFoundError(
            "--audio-only requires an existing manifest.p3m"
        )
    manifest_data = manifest_path.read_bytes()
    audio_paths = sorted(
        {
            path for path in decode_manifest_paths(manifest_data)
            if path.lower().startswith("audio/")
            and path.lower().endswith(".p3w")
        } | {
            f"audio/sfx/{name}.p3w"
            for name in COMBAT_SFX_NAMES
        },
        key=str.lower,
    )
    if not audio_paths:
        raise ValueError("manifest contains no audio streams")

    categories = {
        PurePosixPath(path).parts[1].lower() for path in audio_paths
    }
    if not categories <= {"sfx", "music", "movie"}:
        raise ValueError(
            "unsupported manifest audio categories: "
            + ", ".join(sorted(categories - {"sfx", "music", "movie"}))
        )
    music_archive = (
        CpkArchive(install / "music" / "music.cpk", decoder)
        if "music" in categories else None
    )
    movie_archive = (
        CpkArchive(install / "movie" / "movie.cpk", decoder)
        if "movie" in categories else None
    )
    ending_path = install / "movie" / "movie_end.cpk"
    ending_archive = (
        CpkArchive(ending_path, decoder)
        if "movie" in categories and ending_path.is_file() else None
    )
    generated: list[ManifestInput] = []
    old_size = 0
    for relative_path in audio_paths:
        path = PurePosixPath(relative_path)
        if len(path.parts) != 3:
            raise ValueError(
                f"unsafe manifest audio path: {relative_path!r}"
            )
        category = path.parts[1].lower()
        name = path.stem.lower()
        existing = output / relative_path
        if existing.is_file():
            old_size += existing.stat().st_size
        if category == "sfx":
            pcm = decode_wave_pcm(install / "snd" / f"{name}.wav")
            loop = False
        elif category == "music":
            assert music_archive is not None
            pcm = decode_mp3_pcm(
                music_archive.read(f"music/{name}.mp3"), ffmpeg
            )
            loop = True
        else:
            assert movie_archive is not None
            source_path = f"movie/{name}.bik"
            if source_path in movie_archive.entries:
                source = movie_archive.read(source_path)
            elif (
                ending_archive is not None
                and source_path in ending_archive.entries
            ):
                source = ending_archive.read(source_path)
            else:
                raise FileNotFoundError(source_path)
            pcm = decode_bink_audio(source, ffmpeg)
            loop = False
        generated.append(ManifestInput(
            ENTRY_AUDIO,
            relative_path,
            encode_audio_pcm(pcm, loop=loop),
        ))

    manifest = upsert_manifest_entries(manifest_data, generated)
    parse_pack(manifest, MAGIC_MANIFEST)
    for entry in generated:
        write_atomic(output / entry.relative_path, entry.data)
    write_atomic(manifest_path, manifest)
    new_size = sum(len(entry.data) for entry in generated)
    print(
        "Audio assets: "
        f"files={len(generated)}, old={old_size}, new={new_size}, "
        f"saved={old_size - new_size}, "
        f"elapsed={time.perf_counter() - started:.1f}s"
    )


def build_incremental_game_over_asset(
    install: Path,
    decoder: LzoDecoder,
    output: Path,
) -> None:
    """Rebuild the retail Game Over plate without converting scenes."""
    started = time.perf_counter()
    output = output.resolve()
    manifest_path = output / "manifest.p3m"
    base_path = install / "basedata" / "basedata.cpk"
    if not base_path.is_file():
        raise FileNotFoundError("licensed PAL3 basedata.cpk is missing")
    if not manifest_path.is_file():
        raise FileNotFoundError(
            "--game-over-only requires an existing manifest.p3m"
        )
    archive = CpkArchive(base_path, decoder)
    image_pack = build_game_over_image_pack(
        archive.read("ui/gameover/di.tga")
    )
    parse_pack(image_pack, MAGIC_IMAGE)
    entry = ManifestInput(
        ENTRY_IMAGE,
        "ui/portrait/GAMEOVER.p3i",
        image_pack,
    )
    manifest = upsert_manifest_entries(
        manifest_path.read_bytes(), (entry,)
    )
    parse_pack(manifest, MAGIC_MANIFEST)
    write_atomic(
        output / entry.relative_path,
        encode_storage_blob(image_pack),
    )
    write_atomic(manifest_path, manifest)
    print(
        "Game Over asset: "
        f"logical={len(image_pack)}, "
        f"elapsed={time.perf_counter() - started:.1f}s"
    )


def build_incremental_opening_assets(
    install: Path,
    decoder: LzoDecoder,
    output: Path,
    ffmpeg: Path | None = None,
) -> None:
    """Add the retail new-game opening without rebuilding scene geometry."""
    started = time.perf_counter()
    output = output.resolve()
    manifest_path = output / "manifest.p3m"
    movie_path = install / "movie" / "movie.cpk"
    if not movie_path.is_file():
        raise FileNotFoundError("licensed PAL3 movie.cpk is missing")
    if not manifest_path.is_file():
        raise FileNotFoundError(
            "--opening-only requires an existing manifest.p3m"
        )
    archive = CpkArchive(movie_path, decoder)
    source_path = "movie/pal3op.bik"
    if source_path in archive.entries:
        source = archive.read(source_path)
    else:
        ending_path = install / "movie" / "movie_end.cpk"
        if not ending_path.is_file():
            raise FileNotFoundError(source_path)
        ending_archive = CpkArchive(ending_path, decoder)
        source = ending_archive.read(source_path)
    packed = pack_named_bink_movie(source, "pal3op", ffmpeg)
    generated = (
        ManifestInput(
            ENTRY_MOVIE, "movie/pal3op.p3v", packed.video
        ),
        ManifestInput(
            ENTRY_AUDIO,
            "audio/movie/pal3op.p3w",
            encode_audio_pcm(packed.pcm),
        ),
    )
    manifest = upsert_manifest_entries(
        manifest_path.read_bytes(), generated
    )
    parse_pack(manifest, MAGIC_MANIFEST)
    for entry in generated:
        write_atomic(output / entry.relative_path, entry.data)
    write_atomic(manifest_path, manifest)
    print(
        "Opening assets: "
        f"video={len(packed.video)}, audio={len(generated[1].data)}, "
        f"elapsed={time.perf_counter() - started:.1f}s"
    )


def build_incremental_movie_assets(
    install: Path,
    decoder: LzoDecoder,
    output: Path,
    ffmpeg: Path | None = None,
) -> None:
    """Rebuild only P3V streams whose named resolution profile changed."""
    started = time.perf_counter()
    output = output.resolve()
    manifest_path = output / "manifest.p3m"
    movie_path = install / "movie" / "movie.cpk"
    ending_path = install / "movie" / "movie_end.cpk"
    if not manifest_path.is_file():
        raise FileNotFoundError(
            "--movies-only requires an existing manifest.p3m"
        )
    if not movie_path.is_file():
        raise FileNotFoundError("licensed PAL3 movie.cpk is missing")
    manifest_data = manifest_path.read_bytes()
    movie_entries = sorted(
        path
        for path, (kind, _size, _digest) in
        decode_manifest_file_entries(manifest_data).items()
        if kind == ENTRY_MOVIE
    )
    movie_archive = CpkArchive(movie_path, decoder)
    ending_archive = (
        CpkArchive(ending_path, decoder)
        if ending_path.is_file() else None
    )
    generated: list[ManifestInput] = []
    for relative_path in movie_entries:
        name = Path(relative_path).stem.lower()
        target = output.joinpath(*PurePosixPath(relative_path).parts)
        source_path = f"movie/{name}.bik"
        if source_path in movie_archive.entries:
            source = movie_archive.read(source_path)
        elif ending_archive is not None and (
            source_path in ending_archive.entries
        ):
            source = ending_archive.read(source_path)
        else:
            raise FileNotFoundError(source_path)
        dimensions = movie_dimensions(source)
        if not movie_pack_needs_refresh(target, dimensions):
            continue
        packed = pack_named_bink_movie(source, name, ffmpeg)
        generated.append(ManifestInput(
            ENTRY_MOVIE, relative_path, packed.video
        ))
    if not generated:
        print(
            "Movie assets: current, "
            f"profiles={len(movie_entries)}, files=0"
        )
        return
    manifest = upsert_manifest_entries(manifest_data, generated)
    parse_pack(manifest, MAGIC_MANIFEST)
    for entry in generated:
        write_atomic(output / entry.relative_path, entry.data)
    write_atomic(manifest_path, manifest)
    print(
        "Movie assets: "
        f"profiles={len(movie_entries)}, files={len(generated)}, "
        f"video={sum(len(entry.data) for entry in generated)}, "
        f"elapsed={time.perf_counter() - started:.1f}s"
    )


def build_incremental_combat_actor_assets(
    install: Path,
    decoder: LzoDecoder,
    output: Path,
) -> None:
    """Add missing core battle motions without rebuilding unrelated assets."""
    started = time.perf_counter()
    output = output.resolve()
    manifest_path = output / "manifest.p3m"
    base_path = install / "basedata" / "basedata.cpk"
    if not base_path.is_file():
        raise FileNotFoundError("licensed PAL3 basedata.cpk is missing")
    if not manifest_path.is_file():
        raise FileNotFoundError(
            "--combat-actors-only requires an existing manifest.p3m"
        )
    manifest_data = manifest_path.read_bytes()
    existing_paths = validated_manifest_paths(output, manifest_data)
    existing_actor_keys = {
        (actor_id, action.upper())
        for actor_id, action, path, _flags, _vertices in
            decode_manifest_actor_entries(manifest_data)
        if path.casefold() in existing_paths
    }
    base_archive = CpkArchive(base_path, decoder)
    combat_database = build_combat_data_pack(base_archive).database
    requirements = combat_actor_clip_requirements(
        combat_database, base_archive.entries
    )
    generated: list[ManifestInput] = []
    for role_id, action in requirements:
        actor_id = actor_runtime_id(role_id)
        actor_key = (actor_id, action.upper())
        if actor_key in existing_actor_keys:
            continue
        digest = hashlib.sha256()
        frames, triangles, textures, duration_ticks = build_role_from_path(
            base_archive,
            digest,
            f"role/{role_id}/{action}.mv3",
            ACTOR_TEXTURE_OVERRIDES.get(role_id.casefold()),
        )
        actor_pack = encode_actor_pack(
            frames, triangles, textures, digest.digest(), duration_ticks
        )
        parse_pack(actor_pack)
        generated.append(ManifestInput(
            ENTRY_ACTOR,
            f"role/{role_id}_{action}.p3a",
            actor_pack,
            actor_id=actor_id,
            action=action,
            actor_vertex_count=len(frames[0]),
        ))
        existing_actor_keys.add(actor_key)
    if not generated:
        print(
            "Combat actor assets: current, "
            f"requirements={len(requirements)}, files=0"
        )
        return
    manifest = upsert_manifest_entries(manifest_data, generated)
    parse_pack(manifest, MAGIC_MANIFEST)
    for entry in generated:
        write_atomic(
            output / entry.relative_path,
            encode_storage_blob(entry.data),
        )
    write_atomic(manifest_path, manifest)
    print(
        "Combat actor assets: "
        f"requirements={len(requirements)}, files={len(generated)}, "
        f"logical={sum(len(entry.data) for entry in generated)}, "
        f"elapsed={time.perf_counter() - started:.1f}s"
    )


def build_incremental_movement_actor_assets(
    install: Path,
    decoder: LzoDecoder,
    output: Path,
) -> None:
    """Rebuild main-role movement clips without reconverting all scenes."""
    started = time.perf_counter()
    output = output.resolve()
    manifest_path = output / "manifest.p3m"
    base_path = install / "basedata" / "basedata.cpk"
    if not base_path.is_file():
        raise FileNotFoundError("licensed PAL3 basedata.cpk is missing")
    if not manifest_path.is_file():
        raise FileNotFoundError(
            "--movement-actors-only requires an existing manifest.p3m"
        )
    manifest_data = manifest_path.read_bytes()
    existing = {
        (actor_id, action.upper()): (path, flags, vertices)
        for actor_id, action, path, flags, vertices in
        decode_manifest_actor_entries(manifest_data)
    }
    base_archive = CpkArchive(base_path, decoder)
    generated: list[ManifestInput] = []
    for role_id in ("101", "102", "104", "105", "106", "107", "109"):
        actor_id = actor_runtime_id(role_id)
        for action in ("C02", "C03", "C15"):
            source_path = f"role/{role_id}/{action}.mv3"
            if source_path.casefold() not in base_archive.entries:
                continue
            digest = hashlib.sha256()
            frames, triangles, textures, duration_ticks = (
                build_role_from_path(
                    base_archive,
                    digest,
                    source_path,
                )
            )
            current = existing.get((actor_id, action))
            relative_path = (
                current[0]
                if current is not None
                else f"role/{role_id}_{action}.p3a"
            )
            actor_pack = encode_actor_pack(
                frames,
                triangles,
                textures,
                digest.digest(),
                duration_ticks,
            )
            parse_pack(actor_pack)
            generated.append(ManifestInput(
                ENTRY_ACTOR,
                relative_path,
                actor_pack,
                actor_id=actor_id,
                action=action,
                flags=current[1] if current is not None else 0,
                actor_vertex_count=len(frames[0]),
            ))
    manifest = upsert_manifest_entries(manifest_data, generated)
    parse_pack(manifest, MAGIC_MANIFEST)
    for entry in generated:
        write_atomic(
            output / entry.relative_path,
            encode_storage_blob(entry.data),
        )
    write_atomic(manifest_path, manifest)
    print(
        "Movement actor assets: "
        f"files={len(generated)}, "
        f"logical={sum(len(entry.data) for entry in generated)}, "
        f"elapsed={time.perf_counter() - started:.1f}s"
    )


def refresh_actor_preload_policy(output: Path) -> None:
    """Refresh only manifest actor flags; licensed payloads stay untouched."""
    manifest_path = output.resolve() / "manifest.p3m"
    if not manifest_path.is_file():
        raise FileNotFoundError(
            "--actor-preloads-only requires an existing manifest.p3m"
        )
    updated, changed = defer_summon_actor_preloads(
        manifest_path.read_bytes()
    )
    write_atomic(manifest_path, updated)
    print(
        "Actor preload policy: "
        f"summon_clips={len(SUMMON_ACTOR_CLIPS)}, changed={changed}"
    )


def main() -> None:
    args = parse_args()
    install = locate_install(args.install)
    lzo_path = locate_lzo(args.lzo)
    decoder = LzoDecoder(lzo_path)
    if args.ski_only:
        build_incremental_ski_assets(
            install, decoder, args.output, args.ffmpeg
        )
        return
    if args.scene_only:
        build_incremental_scene_assets(
            install,
            decoder,
            args.output,
            args.scene_only,
            args.font,
            args.ffmpeg,
            args.report_output,
        )
        return
    if args.audio_only:
        build_incremental_audio_assets(
            install, decoder, args.output, args.ffmpeg
        )
        return
    if args.game_over_only:
        build_incremental_game_over_asset(
            install, decoder, args.output
        )
        return
    if args.opening_only:
        build_incremental_opening_assets(
            install, decoder, args.output, args.ffmpeg
        )
        return
    if args.movies_only:
        build_incremental_movie_assets(
            install, decoder, args.output, args.ffmpeg
        )
        return
    if args.combat_actors_only:
        build_incremental_combat_actor_assets(
            install, decoder, args.output
        )
        return
    if args.movement_actors_only:
        build_incremental_movement_actor_assets(
            install, decoder, args.output
        )
        return
    if args.actor_report_only:
        if not args.report_output:
            raise SystemExit("--actor-report-only requires --report-output")
        refresh_actor_requirement_report(
            install, decoder, args.output, args.report_output
        )
        return
    if args.actor_preloads_only:
        refresh_actor_preload_policy(args.output)
        return
    treasure_state_slots = collect_treasure_state_slots(
        install / "scene", decoder
    )
    base_archive_path = install / "basedata" / "basedata.cpk"
    scene_archive_paths = {
        scene_name: install / "scene" / f"{scene_name}.cpk"
        for scene_name in SCENE_SUBSCENES
    }
    if (
        not base_archive_path.is_file()
        or any(
            not path.is_file()
            for path in scene_archive_paths.values()
        )
    ):
        raise SystemExit(
            "PAL3 installation is incomplete: "
            + " / ".join(
                str(path)
                for path in (
                    *scene_archive_paths.values(),
                    base_archive_path,
                )
            )
        )

    base_archive = CpkArchive(base_archive_path, decoder)
    combat_scene = build_combat_scene(base_archive, "Z08")
    combat_build = build_combat_data_pack(base_archive)
    combat_database = combat_build.database
    game_items = combat_build.game_items
    combat_pack = combat_build.pack
    scene_archives = {
        scene_name: CpkArchive(path, decoder)
        for scene_name, path in scene_archive_paths.items()
    }
    external_scene_archives: dict[str, CpkArchive] = {}
    programs: dict[str, object] = {}
    script_packs: dict[str, bytes] = {}
    script_hashes: dict[str, bytes] = {}
    rest_definitions: dict[str, tuple[RestDefinition, ...]] = {}
    shop_definitions: dict[str, tuple[ShopDefinition, ...]] = {}
    scene_builds: list[tuple[str, dict[str, object]]] = []
    occupied_treasure_slots: dict[int, str] = {}
    font_path = locate_font(args.font)
    for scene_name, subscenes in SCENE_SUBSCENES.items():
        scene_archive = scene_archives[scene_name]
        sce_data = scene_archive.read(f"{scene_name.lower()}.sce")
        sce_program = apply_script_scene_aliases(
            scene_name, decode_sce(read_sce(sce_data))
        )
        sce_source_sha256 = hashlib.sha256(sce_data).digest()
        programs[scene_name] = sce_program
        script_hashes[scene_name] = sce_source_sha256
        rest_paths = sorted({
            instruction.operands[0]
            for procedure in sce_program.procedures
            for instruction in procedure.instructions
            if instruction.opcode == 119
        }, key=str.lower)
        shop_paths = sorted({
            instruction.operands[0]
            for procedure in sce_program.procedures
            for instruction in procedure.instructions
            if instruction.opcode == 100
        }, key=str.lower)
        pack_source = hashlib.sha256()
        pack_source.update(b"sce\0")
        pack_source.update(sce_data)
        scene_rests_list: list[RestDefinition] = []
        for path in rest_paths:
            source = base_archive.read(path)
            pack_source.update(path.lower().encode("utf-8"))
            pack_source.update(b"\0")
            pack_source.update(source)
            scene_rests_list.append(
                parse_rest_definition(source, path)
            )
        scene_shops_list: list[ShopDefinition] = []
        for path in shop_paths:
            source = base_archive.read(path)
            pack_source.update(path.lower().encode("utf-8"))
            pack_source.update(b"\0")
            pack_source.update(source)
            shop = parse_shop_definition(source, path)
            for item_id in shop.item_ids:
                item = combat_database.items.get(item_id)
                if item is None:
                    raise ValueError(
                        f"shop {path} references missing item "
                        f"{item_id}"
                    )
                if item.price <= 0:
                    raise ValueError(
                        f"shop {path} item {item_id} has "
                        "non-positive price"
                    )
            scene_shops_list.append(shop)
        scene_rests = tuple(scene_rests_list)
        scene_shops = tuple(scene_shops_list)
        rest_definitions[scene_name] = scene_rests
        shop_definitions[scene_name] = scene_shops
        script_packs[scene_name] = encode_script_pack(
            sce_program,
            pack_source.digest(),
            scene_rests,
            scene_shops,
        )
        for subscene in subscenes:
            scn_file = read_scn(
                scene_archive.read(f"{subscene}.scn")
            )
            map_scene_name = scn_file.cpk_name.upper()
            map_archive = scene_archive
            if map_scene_name != scene_name:
                map_archive = external_scene_archives.get(
                    map_scene_name
                )
                if map_archive is None:
                    map_archive_path = (
                        install / "scene" / f"{map_scene_name}.cpk"
                    )
                    if not map_archive_path.is_file():
                        raise FileNotFoundError(
                            f"{scene_name}/{subscene} declares "
                            f"missing map archive {map_archive_path}"
                        )
                    map_archive = CpkArchive(
                        map_archive_path, decoder
                    )
                    external_scene_archives[
                        map_scene_name
                    ] = map_archive
            scene_builds.append(
                (
                    scene_name,
                    build_scene_subscene(
                        scene_name,
                        scene_archive,
                        base_archive,
                        sce_program,
                        subscene,
                        map_archive,
                        treasure_state_slots,
                        occupied_treasure_slots,
                    ),
                )
            )

    bigmap_sce_data = base_archive.read("ui/bigmap/bigmap.sce")
    bigmap_program = decode_sce(read_sce(bigmap_sce_data))
    programs["BIGMAP"] = bigmap_program
    script_hashes["BIGMAP"] = hashlib.sha256(
        bigmap_sce_data
    ).digest()
    rest_definitions["BIGMAP"] = ()
    shop_definitions["BIGMAP"] = ()
    script_packs["BIGMAP"] = encode_script_pack(
        bigmap_program,
        script_hashes["BIGMAP"],
        (),
    )

    role_digest = hashlib.sha256()
    frames, role_triangles, role_texture, role_duration_ticks = build_role(
        base_archive, role_digest
    )
    actor_pack = encode_actor_pack(
        frames,
        role_triangles,
        role_texture,
        role_digest.digest(),
        role_duration_ticks,
    )
    actor_clip_specs = list(ADDITIONAL_ACTOR_CLIPS)
    actor_clip_keys = {
        (actor_runtime_id(role_id), action.upper())
        for role_id, action in actor_clip_specs
    }
    for role_id, action in combat_actor_clip_requirements(
        combat_database, base_archive.entries
    ):
        actor_key = (actor_runtime_id(role_id), action.upper())
        if actor_key in actor_clip_keys:
            continue
        actor_clip_specs.append((role_id, action))
        actor_clip_keys.add(actor_key)
    legacy_actor_requirements: list[tuple[str, str]] = []
    unavailable_actor_requirements: list[tuple[str, str]] = []
    form_alternate_actor_requirements: list[tuple[str, str]] = []
    retail_noop_actor_requirements: list[tuple[str, str]] = []
    optional_hidden_actor_requirements: list[tuple[str, str]] = []
    unresolved_script_actor_requirements: list[
        tuple[str, str]
    ] = []
    baseline_actor_requirements = {
        requirement
        for _scene_name, scene_build in scene_builds
        for requirement in scene_build["actor_clips"]
    }
    required_baseline_actor_requirements = {
        requirement
        for _scene_name, scene_build in scene_builds
        for requirement in scene_build["required_actor_clips"]
    }
    script_actor_requirements = {
        requirement
        for _scene_name, scene_build in scene_builds
        for requirement in scene_build["script_actor_clips"]
    }
    discovered_actor_requirements = sorted(
        baseline_actor_requirements | script_actor_requirements
    )
    for requirement in discovered_actor_requirements:
        role_id, action = requirement
        actor_key = (actor_runtime_id(role_id), action.upper())
        if actor_key == (101, "J01") or actor_key in actor_clip_keys:
            continue
        mv3_path = f"role/{role_id}/{action}.mv3".lower()
        if mv3_path not in base_archive.entries:
            msh_path = f"role/{role_id}/{role_id}.msh".lower()
            mov_path = f"role/{role_id}/{action}.mov".lower()
            texture_path = f"role/{role_id}/{role_id}.tga".lower()
            missing_status = classify_missing_actor_requirement(
                requirement,
                baseline_actor_requirements,
                required_baseline_actor_requirements,
                script_actor_requirements,
            )
            alternate = actor_alternate_form_requirement(
                base_archive.entries, requirement
            )
            if (
                msh_path in base_archive.entries
                and mov_path in base_archive.entries
                and texture_path in base_archive.entries
            ):
                legacy_actor_requirements.append((role_id, action))
            elif known_retail_actor_noop(requirement):
                retail_noop_actor_requirements.append(requirement)
                continue
            elif (
                alternate is not None
                and alternate in script_actor_requirements
            ):
                form_alternate_actor_requirements.append(requirement)
                continue
            elif missing_status == "ambiguous":
                unresolved_script_actor_requirements.append(
                    (role_id, action)
                )
                continue
            elif missing_status == "hidden_optional":
                optional_hidden_actor_requirements.append(
                    (role_id, action)
                )
                continue
            else:
                unavailable_actor_requirements.append((role_id, action))
                continue
        actor_clip_specs.append((role_id, action))
        actor_clip_keys.add(actor_key)
    actor_clip_packs: list[ManifestInput] = []
    for clip_index, (role_id, action) in enumerate(
        actor_clip_specs
    ):
        clip_digest = hashlib.sha256()
        try:
            if (role_id, action) in legacy_actor_requirements:
                clip_frames, clip_triangles, clip_texture, clip_duration_ticks = (
                    build_role_from_legacy_path(
                        base_archive,
                        clip_digest,
                        role_id,
                        action,
                    )
                )
            else:
                clip_frames, clip_triangles, clip_texture, clip_duration_ticks = (
                    build_role_from_path(
                        base_archive,
                        clip_digest,
                        f"role/{role_id}/{action}.mv3",
                        ACTOR_TEXTURE_OVERRIDES.get(role_id.casefold()),
                    )
                )
        except (FileNotFoundError, IndexError, ValueError) as error:
            raise ValueError(
                f"actor clip conversion failed for "
                f"{role_id}/{action}: {error}"
            ) from error
        clip_pack = encode_actor_pack(
            clip_frames,
            clip_triangles,
            clip_texture,
            clip_digest.digest(),
            clip_duration_ticks,
        )
        parse_pack(clip_pack)
        actor_clip_packs.append(
            ManifestInput(
                ENTRY_ACTOR,
                f"role/{role_id}_{action}.p3a",
                clip_pack,
                actor_id=actor_runtime_id(role_id),
                action=action,
                flags=(
                    ACTOR_FLAG_PRELOAD
                    if clip_index < PRELOADED_ACTOR_CLIP_COUNT
                    else 0
                ),
                actor_vertex_count=len(clip_frames[0]),
            )
        )
    for role_id, action, texture_name, texture_action in (
        ADDITIONAL_ACTOR_TEXTURES
    ):
        texture_digest = hashlib.sha256()
        (
            texture_frames,
            texture_triangles,
            texture_pixels,
            texture_duration_ticks,
        ) = build_role_from_path(
            base_archive,
            texture_digest,
            f"role/{role_id}/{action}.mv3",
            f"role/{role_id}/{texture_name}.tga",
        )
        texture_pack = encode_actor_pack(
            texture_frames,
            texture_triangles,
            texture_pixels,
            texture_digest.digest(),
            texture_duration_ticks,
        )
        parse_pack(texture_pack)
        actor_clip_packs.append(
            ManifestInput(
                ENTRY_ACTOR,
                f"role/{role_id}_TEX_{texture_action}.p3a",
                texture_pack,
                actor_id=actor_runtime_id(role_id),
                action=texture_action,
                actor_vertex_count=len(texture_frames[0]),
            )
        )
    sailing_digest = hashlib.sha256()
    (
        sailing_frames,
        sailing_triangles,
        sailing_textures,
        sailing_duration_ticks,
    ) = build_role_from_pol_path(
        base_archive,
        sailing_digest,
        "subgame/row/q17/q17/q17.pol",
    )
    sailing_pack = encode_actor_pack(
        sailing_frames,
        sailing_triangles,
        sailing_textures,
        sailing_digest.digest(),
        sailing_duration_ticks,
    )
    parse_pack(sailing_pack)
    actor_clip_packs.append(
        ManifestInput(
            ENTRY_ACTOR,
            "role/Q17_ROW.p3a",
            sailing_pack,
            actor_id=SAILING_ACTOR_ID,
            action=SAILING_ACTOR_ACTION,
            flags=ACTOR_FLAG_PRELOAD,
            actor_vertex_count=len(sailing_frames[0]),
        )
    )
    for actor_id, action, pack_path, pol_path in SKI_ACTOR_SPECS:
        ski_digest = hashlib.sha256()
        ski_frames, ski_triangles, ski_textures, ski_duration_ticks = (
            build_role_from_pol_path(
                base_archive, ski_digest, pol_path
            )
        )
        ski_pack = encode_actor_pack(
            ski_frames,
            ski_triangles,
            ski_textures,
            ski_digest.digest(),
            ski_duration_ticks,
        )
        parse_pack(ski_pack)
        actor_clip_packs.append(
            ManifestInput(
                ENTRY_ACTOR,
                pack_path,
                ski_pack,
                actor_id=actor_id,
                action=action,
                flags=ACTOR_FLAG_PRELOAD,
                actor_vertex_count=len(ski_frames[0]),
            )
        )

    image_packs: dict[str, bytes] = {}
    image_packs["ui/portrait/BIGMAP.p3i"] = (
        build_ui_image_pack(
            base_archive.read("ui/bigmap/map/bigmap0.tga"),
            max_width=240,
            max_height=240,
        )
    )
    image_packs["ui/portrait/APPRAISE.p3i"] = (
        build_ui_image_pack(
            base_archive.read(
                "subgame/appraise/exhibit/exhibitbk.tga"
            ),
            max_width=320,
            max_height=240,
        )
    )
    encamp_background, encamp_heads = build_encamp_image_packs(
        base_archive.read(
            "subgame/encampment/encamp_scene/0.jpg"
        ),
        base_archive.read(
            "subgame/encampment/turntable.tga"
        ),
        tuple(
            base_archive.read(
                f"subgame/encampment/head{index}.tga"
            )
            for index in range(5)
        ),
    )
    image_packs["ui/portrait/ENCAMPBG.p3i"] = (
        encamp_background
    )
    image_packs["ui/portrait/ENCAMPHEADS.p3i"] = encamp_heads
    image_packs["ui/portrait/NAVBEE.p3i"] = (
        build_ui_sprite_pack(
            base_archive.read("effect/mifeng .dds"),
            expected_width=64,
            expected_height=64,
        )
    )
    image_packs["ui/portrait/SKITIME.p3i"] = (
        build_ui_image_pack(
            base_archive.read("subgame/skee/skeetimebk.tga"),
            max_width=128,
            max_height=128,
        )
    )
    image_packs["ui/portrait/GAMEOVER.p3i"] = (
        build_game_over_image_pack(
            base_archive.read("ui/gameover/di.tga")
        )
    )
    image_packs["ui/portrait/RESULTUI.p3i"] = (
        build_combat_result_image_pack(
            base_archive.read("ui/combat/result/bigwin.tga"),
            base_archive.read("ui/combat/result/biglose.tga"),
            base_archive.read("ui/combat/result/back.tga"),
            base_archive.read(
                "ui/combat/result/panel/levelup.tga"
            ),
            base_archive.read(
                "ui/combat/result/panel/getitem.tga"
            ),
        )
    )
    image_packs["ui/portrait/COMBATUI.p3i"] = (
        build_combat_command_image_pack(
            base_archive.read("ui/combat/control/back.tga"),
            tuple(
                base_archive.read(
                    f"ui/combat/control/{name}1.tga"
                )
                for name in COMBAT_COMMAND_ICON_NAMES
            ),
            tuple(
                base_archive.read(
                    f"ui/combat/control/{name}3.tga"
                )
                for name in COMBAT_COMMAND_ICON_NAMES
            ),
        )
    )
    image_packs["ui/portrait/COMBATLISTUI.p3i"] = (
        build_combat_list_image_pack(
            base_archive.read(
                "ui/combat/control/magiclist/magicpanel.tga"
            ),
            base_archive.read(
                "ui/combat/control/skilllist/skillpanel.tga"
            ),
            base_archive.read(
                "ui/combat/control/itemlist/itempanel.tga"
            ),
            base_archive.read(
                "ui/combat/control/itemlist/selpic.tga"
            ),
            base_archive.read("ui/combat/pointer/pointer.cvd"),
            base_archive.read("ui/combat/pointer/01.tga"),
        )
    )
    image_packs["ui/portrait/COMBATAIUI.p3i"] = (
        build_combat_ai_image_pack(
            base_archive.read("ui/combat/control/ai/back.tga"),
            tuple(
                base_archive.read(
                    f"ui/combat/control/ai/ai{state}.tga"
                )
                for state in range(2)
            ),
            tuple(
                base_archive.read(
                    "ui/combat/control/ai/"
                    f"affirmative{state}.tga"
                )
                for state in range(2)
            ),
            tuple(
                tuple(
                    base_archive.read(
                        "ui/combat/control/ai/"
                        f"{name}{state}.tga"
                    )
                    for state in range(2)
                )
                for name in ("attack", "magic", "skill", "item")
            ),
            tuple(
                base_archive.read(
                    f"ui/combat/control/ai/ok{state}.tga"
                )
                for state in range(3)
            ),
            tuple(
                base_archive.read(
                    f"ui/combat/control/ai/{name}.tga"
                )
                for name in (
                    "jingtian", "xuejian", "longkui",
                    "zixuan", "changqing"
                )
            ),
        )
    )
    image_packs["ui/portrait/KILLFLY.p3i"] = (
        build_kill_fly_image_pack(
            base_archive.read("subgame/killflyer/kill.tga"),
            base_archive.read("subgame/killflyer/kill_pa.tga"),
            base_archive.read(
                "subgame/killflyer/flyer_nor.tga"
            ),
            base_archive.read(
                "subgame/killflyer/flyer_gold.tga"
            ),
            base_archive.read(
                "subgame/killflyer/flyerdie.tga"
            ),
        )
    )
    caption_names = {
        name
        for program in programs.values()
        for name in script_string_operands(program, 86)
    }
    for name in sorted(caption_names, key=str.lower):
        if (
            not 1 <= len(name) <= 12
            or not name.isascii()
            or not name.isalnum()
        ):
            raise ValueError(f"unsafe PAL3 caption name {name!r}")
        asset_name = f"CAP{name.upper()}"
        image_packs[f"ui/portrait/{asset_name}.p3i"] = (
            build_ui_image_pack(
                base_archive.read(
                    f"caption/{name.lower()}.tga"
                ),
                max_width=320,
                max_height=240,
            )
        )
    audio_files: dict[str, bytes] = {}
    for name in COMBAT_SFX_NAMES:
        source = install / "snd" / f"{name}.wav"
        if not source.is_file():
            raise SystemExit(f"PAL3 combat SFX is missing: {source}")
        audio_files[f"audio/sfx/{name}.p3w"] = encode_audio_pcm(
            decode_wave_pcm(source)
        )
    music_names = {
        name
        for program in programs.values()
        for name in script_string_operands(program, 133)
        if name.lower() != "none"
    }
    music_archive = None
    if music_names:
        music_archive_path = install / "music" / "music.cpk"
        if not music_archive_path.is_file():
            raise SystemExit(
                f"PAL3 music archive is missing: {music_archive_path}"
            )
        music_archive = CpkArchive(music_archive_path, decoder)
    for program in programs.values():
        for avatar_name in script_avatar_names(program):
            relative_path = f"ui/portrait/{avatar_name}.p3i"
            if relative_path not in image_packs:
                source = base_archive.read(
                    portrait_source_path(base_archive, avatar_name)
                )
                image_packs[relative_path] = build_ui_image_pack(
                    source
                )
        for name in script_string_operands(program, 79):
            for asset_name, source in licensed_sfx_sources(
                install, name
            ):
                relative_path = f"audio/sfx/{asset_name}.p3w"
                if relative_path in audio_files:
                    continue
                audio_files[relative_path] = encode_audio_pcm(
                    decode_wave_pcm(source)
                )
    for name in sorted(music_names, key=str.lower):
        assert music_archive is not None
        source = music_archive.read(f"music/{name.lower()}.mp3")
        audio_files[f"audio/music/{name.lower()}.p3w"] = (
            encode_audio_pcm(
                decode_mp3_pcm(source, args.ffmpeg),
                loop=True,
            )
        )
    movie_names = {
        name
        for program in programs.values()
        for name in script_string_operands(program, 115)
    }
    # The retail global init.sce owns this movie rather than any scene SCE:
    # Movie(pal3op) -> LoadScene(Q01, yn09a) -> Call(1001).
    movie_names.add("pal3op")
    movie_files: dict[str, bytes] = {}
    if movie_names:
        movie_archive_path = install / "movie" / "movie.cpk"
        ending_archive_path = (
            install / "movie" / "movie_end.cpk"
        )
        if not movie_archive_path.is_file():
            raise SystemExit(
                f"PAL3 movie archive is missing: {movie_archive_path}"
            )
        movie_archive = CpkArchive(movie_archive_path, decoder)
        ending_archive = (
            CpkArchive(ending_archive_path, decoder)
            if ending_archive_path.is_file()
            else None
        )
        for name in sorted(movie_names, key=str.lower):
            source_path = f"movie/{name.lower()}.bik"
            if source_path in movie_archive.entries:
                source = movie_archive.read(source_path)
            elif (
                ending_archive is not None
                and source_path in ending_archive.entries
            ):
                source = ending_archive.read(source_path)
            else:
                raise SystemExit(
                    f"PAL3 movie is missing from movie.cpk and "
                    f"movie_end.cpk: {source_path}"
                )
            packed_movie = pack_named_bink_movie(
                source, name, args.ffmpeg
            )
            normalized = name.lower()
            movie_files[f"movie/{normalized}.p3v"] = (
                packed_movie.video
            )
            audio_files[f"audio/movie/{normalized}.p3w"] = (
                encode_audio_pcm(packed_movie.pcm)
            )

    for _scene_name, scene_build in scene_builds:
        parse_pack(scene_build["pack"])
    parse_pack(combat_scene["pack"])
    parse_pack(combat_pack)
    parse_pack(actor_pack)
    for script_pack in script_packs.values():
        parse_pack(script_pack)
    font_pack = build_font_pack_for_programs(
        programs.values(),
        font_path,
        extra_texts=(
            *(actor.name for actor in combat_database.actors.values()),
            *(skill.name for skill in combat_database.skills.values()),
            *(item.name for item in game_items),
            *(
                text
                for definitions in rest_definitions.values()
                for rest in definitions
                for text in (
                    rest.npc_name,
                    rest.prompt,
                    rest.enough,
                    rest.not_enough,
                    rest.end,
                )
            ),
            *(
                text
                for definitions in shop_definitions.values()
                for shop in definitions
                for text in (
                    shop.merchant_name,
                    shop.begin_talk,
                    shop.entry_buy,
                    shop.entry_sale,
                    shop.normal_accept,
                    shop.normal_cancel,
                    shop.no_money,
                    shop.leave,
                )
            ),
            "住宿",
            "离开",
            "文",
            "大地图",
            "关闭",
            "大地图尚未开启",
            "四方四象枢",
            "东枢",
            "西枢",
            "南枢",
            "北枢",
            "确定/触摸：醒来",
            "全队精恢复",
            "好感",
            "精气神全满",
            "再次确定返回",
            "打苍蝇",
            "触摸直接挥拍",
            "结束",
            "挥拍",
            "景天",
            "雪见",
            "龙葵",
            "紫萱",
            "长卿",
            "买入",
            "卖出",
            "离开",
            "金钱",
            "持有",
            "购买",
            "出售",
            "购买成功",
            "出售成功",
            "金钱不足",
            "背包已满",
            "没有可卖物品",
            "新安当经营",
            "经营设定",
            "总投资",
            "出售物品",
            "购买死当物",
            "领取分红",
            "增资十二万五千文",
            "休息恢复",
            "陈列古董",
            "经营方针",
            "当期",
            "利率",
            "拆当率",
            "来者不拒",
            "灵丹妙药",
            "南北杂货",
            "奇珍异宝",
            "长",
            "中",
            "短",
            "高",
            "低",
            "已是甲级当铺",
            "投资需要十二万五千文",
            "投资成功",
            "丙级后可调整经营",
            "经营设定已更新",
            "丁级后开放死当物",
            "丁级后才有分红",
            "乙级后开放休息",
            "丁级后开放陈列",
            "当前没有可领分红",
            "分红已领取",
            "全队已经休息恢复",
            "没有可陈列古董",
            "古董陈列中",
            "此死当物已经购得",
            "购得死当物",
            "已购",
            "返回",
            "古董鉴定",
            "兽面纹爵",
            "玉双龙首璜",
            "玉蝉出牙环",
            "青瓷薰炉",
            "白釉烛台",
            "请选择真品特征",
            "外沿完整，重量较重",
            "外沿缺口，重量较轻",
            "玉质透明，边缘锋利",
            "玉有瑕疵，边缘厚平",
            "表面有细微裂纹",
            "表面没有裂纹",
            "十四孔，底部有裂痕",
            "十六孔，底部无裂痕",
            "底纹偏暗，立柱较短",
            "底部较亮，立柱较长",
            "确定选择",
            "赠送衣物",
            "请选择要赠送的衣服",
            "神兵冶炼",
            "缺少所需矿石",
            "冶炼成功",
            "冶炼",
            "没有可用项目",
            "必须选择",
            *COMBAT_RESULT_TEXTS,
        ),
    )
    parse_pack(font_pack)
    for image_pack in image_packs.values():
        parse_pack(image_pack)

    scene_entries = [
        (
            f"scene/{scene_name}_{scene_build['subscene']}.p3s",
            scene_build["pack"],
        )
        for scene_name, scene_build in scene_builds
    ]
    actor_relative = "role/101_J01.p3a"
    script_entries = [
        (f"script/{scene_name}.p3c", script_packs[scene_name])
        for scene_name in (*SCENE_SUBSCENES, "BIGMAP")
    ]
    font_entries = [("ui/PAL3.p3f", font_pack)]
    combat_entries = [
        ("combat/scene/Z08.p3s", combat_scene["pack"]),
        ("combat/PAL3.p3b", combat_pack),
    ]
    manifest_entries = [
        ManifestInput(ENTRY_SCENE, relative_path, pack_data)
        for relative_path, pack_data in scene_entries
    ]
    manifest_entries.append(
        ManifestInput(
            ENTRY_ACTOR,
            actor_relative,
            actor_pack,
            actor_id=101,
            action="J01",
            flags=ACTOR_FLAG_PRELOAD,
            actor_vertex_count=len(frames[0]),
        )
    )
    manifest_entries.extend(
        ManifestInput(ENTRY_SCRIPT, relative_path, pack_data)
        for relative_path, pack_data in script_entries
    )
    manifest_entries.extend(
        ManifestInput(ENTRY_FONT, relative_path, pack_data)
        for relative_path, pack_data in font_entries
    )
    manifest_entries.extend(actor_clip_packs)
    manifest_entries.extend(
        ManifestInput(ENTRY_AUDIO, relative_path, audio_data)
        for relative_path, audio_data in sorted(audio_files.items())
    )
    manifest_entries.extend(
        ManifestInput(ENTRY_IMAGE, relative_path, image_pack)
        for relative_path, image_pack in sorted(image_packs.items())
    )
    manifest_entries.extend(
        ManifestInput(ENTRY_MOVIE, relative_path, movie_data)
        for relative_path, movie_data in sorted(movie_files.items())
    )
    manifest_entries.extend(
        ManifestInput(
            ENTRY_SCENE
            if relative_path.endswith(".p3s")
            else ENTRY_COMBAT,
            relative_path,
            pack_data,
        )
        for relative_path, pack_data in combat_entries
    )
    manifest = encode_manifest(manifest_entries)
    parse_pack(manifest)

    output = args.output.resolve()
    manifest_path = output / "manifest.p3m"
    previous_paths: set[str] = set()
    if manifest_path.is_file():
        previous_paths = decode_manifest_paths(
            manifest_path.read_bytes()
        )
    current_paths = {
        entry.relative_path for entry in manifest_entries
    }
    for relative_path, pack_data in scene_entries:
        write_atomic(
            output / relative_path,
            encode_storage_blob(pack_data),
        )
    write_atomic(
        output / actor_relative,
        encode_storage_blob(actor_pack),
    )
    for relative_path, pack_data in script_entries:
        write_atomic(
            output / relative_path,
            encode_storage_blob(pack_data),
        )
    for relative_path, pack_data in font_entries:
        write_atomic(
            output / relative_path,
            encode_storage_blob(pack_data),
        )
    for entry in actor_clip_packs:
        write_atomic(
            output / entry.relative_path,
            encode_storage_blob(entry.data),
        )
    for relative_path, audio_data in audio_files.items():
        write_atomic(output / relative_path, audio_data)
    for relative_path, image_pack in image_packs.items():
        write_atomic(
            output / relative_path,
            encode_storage_blob(image_pack),
        )
    for relative_path, movie_data in movie_files.items():
        write_atomic(output / relative_path, movie_data)
    for relative_path, pack_data in combat_entries:
        write_atomic(
            output / relative_path,
            encode_storage_blob(pack_data),
        )
    write_atomic(manifest_path, manifest)
    for relative_path in sorted(previous_paths - current_paths):
        stale = (output / relative_path).resolve()
        if output not in stale.parents:
            raise ValueError(
                f"stale output escaped root: {relative_path!r}"
            )
        if stale.is_file():
            stale.unlink()
        parent = stale.parent
        while parent != output:
            try:
                parent.rmdir()
            except OSError:
                break
            parent = parent.parent
    generated_suffixes = {
        ".p3a",
        ".p3b",
        ".p3c",
        ".p3f",
        ".p3i",
        ".p3m",
        ".p3s",
        ".p3t",
        ".p3w",
        ".p3v",
    }
    allowed_paths = current_paths | {"manifest.p3m"}
    for candidate in sorted(
        path for path in output.rglob("*")
        if path.is_file() and
        path.suffix.lower() in generated_suffixes
    ):
        relative_path = candidate.relative_to(output).as_posix()
        if relative_path not in allowed_paths:
            candidate.unlink()
    coverage_paths: dict[str, Path] = {}
    if args.report_output:
        remove_incremental_actor_requirement_reports(
            args.report_output
        )
        legacy_report_path = (
            args.report_output.resolve()
            / "scene-legacy-actor-requirements.txt"
        )
        write_actor_requirement_report(
            legacy_report_path,
            legacy_actor_requirements,
            unavailable_actor_requirements,
            (),
            form_alternate_actor_requirements,
            retail_noop_actor_requirements,
            optional_hidden_actor_requirements,
            unresolved_script_actor_requirements,
        )
        for scene_name, program in programs.items():
            coverage_path = (
                args.report_output.resolve()
                / f"{scene_name}-sce-coverage.json"
            )
            write_coverage_report(
                coverage_path,
                build_coverage_report(
                    program,
                    source_name=(
                        "basedata.cpk:ui/bigmap/bigmap.sce"
                        if scene_name == "BIGMAP"
                        else (
                            f"scene/{scene_name}.cpk:"
                            f"{scene_name.lower()}.sce"
                        )
                    ),
                    source_sha256=script_hashes[scene_name].hex(),
                ),
            )
            coverage_paths[scene_name] = coverage_path

    print(f"PAL3 install: {install}")
    print(f"LZO library: {lzo_path}")
    print(f"Dialogue font: {font_path}")
    for scene_name, scene_build in scene_builds:
        print(
            f"Scene {scene_name}/{scene_build['subscene']} pack: "
            f"{scene_build['triangle_count']} triangles, "
            f"{scene_build['texture_count']} textures, "
            f"{scene_build['sector_count']} sectors, "
            f"{scene_build['nav_layer_count']} NAV layers, "
            f"{scene_build['role_count']} roles, "
            f"{scene_build['node_count']} nodes, "
            f"{scene_build['light_count']} lights, "
            f"{scene_build['static_pol_instances']} static POL "
            f"instances, "
            f"{scene_build['static_cvd_instances']} static CVD "
            f"instances, "
            f"CRC={zlib.crc32(scene_build['pack']):08x}"
        )
    print(
        f"Actor pack: {len(frames)} frames, {len(frames[0])} vertices, "
        f"{len(role_triangles)} triangles, CRC={zlib.crc32(actor_pack):08x}"
    )
    print(
        "Actor action packs: "
        + ", ".join(
            entry.relative_path for entry in actor_clip_packs
        )
    )
    print(
        "Legacy MSH+MOV actor packs: "
        + (
            ", ".join(
                f"{role_id}/{action}"
                for role_id, action in legacy_actor_requirements
            )
            if legacy_actor_requirements
            else "none"
        )
    )
    print(
        "Unavailable scene actor requirements: "
        + (
            ", ".join(
                f"{role_id}/{action}"
                for role_id, action in unavailable_actor_requirements
            )
            if unavailable_actor_requirements
            else "none"
        )
    )
    print(
        "Optional hidden SCN actor requirements: "
        + (
            ", ".join(
                f"{role_id}/{action}"
                for role_id, action in optional_hidden_actor_requirements
            )
            if optional_hidden_actor_requirements
            else "none"
        )
    )
    print(
        "Long Kui alternate-form actor requirements: "
        + (
            ", ".join(
                f"{role_id}/{action}"
                for role_id, action in form_alternate_actor_requirements
            )
            if form_alternate_actor_requirements
            else "none"
        )
    )
    print(
        "Known retail no-source actor no-ops: "
        + (
            ", ".join(
                f"{role_id}/{action}"
                for role_id, action in retail_noop_actor_requirements
            )
            if retail_noop_actor_requirements
            else "none"
        )
    )
    print(
        "Ambiguous inferred scene script actor requirements: "
        + (
            ", ".join(
                f"{role_id}/{action}"
                for role_id, action in
                unresolved_script_actor_requirements
            )
            if unresolved_script_actor_requirements
            else "none"
        )
    )
    print(
        "Audio files: "
        + ", ".join(sorted(audio_files))
    )
    print(
        "Movie files: "
        + ", ".join(sorted(movie_files))
    )
    print(
        "Portrait files: "
        + ", ".join(sorted(image_packs))
    )
    print(
        f"Combat scene {combat_scene['name']}: "
        f"{combat_scene['triangle_count']} triangles, "
        f"{combat_scene['texture_count']} textures, "
        f"{combat_scene['sector_count']} sectors, "
        f"{combat_scene['light_count']} lights, "
        f"CRC={zlib.crc32(combat_scene['pack']):08x}"
    )
    print(
        f"Combat data: {len(combat_database.actors)} actors, "
        f"{len(combat_database.skills)} skills, "
        f"{len(combat_database.items)} items parsed, "
        f"{len(game_items)} game items packed, "
        f"CRC={zlib.crc32(combat_pack):08x}"
    )
    for scene_name, program in programs.items():
        print(
            f"Script {scene_name} pack: "
            f"{len(program.procedures)} procedures, "
            f"{sum(len(proc.instructions) for proc in program.procedures)} "
            f"instructions, {len(program.opcode_counts())} opcodes, "
            f"CRC={zlib.crc32(script_packs[scene_name]):08x}"
        )
    print(f"Shared PAL3 font pack: {len(font_pack)} bytes")
    if args.report_output:
        for coverage_path in coverage_paths.values():
            print(f"SCE coverage: {coverage_path}")
    print(f"Device assets: {output}")


if __name__ == "__main__":
    main()
