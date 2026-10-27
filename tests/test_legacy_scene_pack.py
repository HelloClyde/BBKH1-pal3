from __future__ import annotations

import sys
import unittest
from pathlib import Path
from types import SimpleNamespace


PROJECT_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PROJECT_ROOT / "tools" / "legacy_assets"))

from pack_scene import (  # noqa: E402
    OBJECT_ANIMATION,
    SCENE_INFO,
    TEXTURE_SIZE,
    SCN_NODE,
    SCN_INFO,
    SCN_ROLE,
    SCENE_ENCOUNTER,
    SCENE_PICKUP,
    encode_scene_progress,
    encode_scene_pack,
)
from pal3_pack import SectionType, parse_pack  # noqa: E402


class ScenePackTests(unittest.TestCase):
    def test_hold_metadata_refresh_preserves_every_other_field(self) -> None:
        from pack_scene import encode_role_hold_metadata
        from refresh_npc_metadata import update_pack
        scn = self.make_scn()
        self.assertEqual(encode_role_hold_metadata(scn.roles[0]), 0)
        triangle = (((0, 0, 0, 0, 0), (1, 0, 0, 0, 0), (0, 0, 1, 0, 0)), 0, 0)
        old = encode_scene_pack([triangle], [0] * (TEXTURE_SIZE * TEXTURE_SIZE), 1, [self.make_layer()],
            [((0, 0, 0), (1, 1, 1), 0, 1, 1, 0)], scn, self.make_lgt(), bytes(32))
        for height, animated, expected in ((-173, 0, 0x8000ff53),
                (153, 1, 0x80010099), (0, 0, 0x80000000)):
            scn.roles[0].fixed_height = height
            scn.roles[0].hold_animated = animated
            self.assertEqual(encode_role_hold_metadata(scn.roles[0]), expected)
            result = update_pack(old, {scn.roles[0].index: scn.roles[0]})
            packed = parse_pack(result)
            self.assertEqual(packed.source_sha256, parse_pack(old).source_sha256)
            self.assertEqual(update_pack(result, {scn.roles[0].index: scn.roles[0]}), result)
            for section in parse_pack(old).sections:
                actual = bytes(packed.section(section.type).data)
                if section.type == SectionType.SCENE_ROLES:
                    self.assertEqual(actual[:-4], bytes(section.data)[:-4])
                    self.assertEqual(SCN_ROLE.unpack(actual)[-1], expected)
                else:
                    self.assertEqual(actual, bytes(section.data))
        scn.roles[0].hold_animated = 2
        with self.assertRaises(ValueError):
            encode_role_hold_metadata(scn.roles[0])
        scn.roles[0].hold_animated = 0
        scn.roles[0].fixed_height = 32768
        with self.assertRaises(ValueError):
            encode_role_hold_metadata(scn.roles[0])

    def test_missing_original_initial_pose_has_narrow_repair(self) -> None:
        from build_assets import ACTOR_INITIAL_ACTION_REPAIRS, scene_actor_requirements
        self.assertEqual(ACTOR_INITIAL_ACTION_REPAIRS, {("230", "Z5"): "Z1"})
        scn = self.make_scn()
        scn.roles[0].name = "230"
        scn.roles[0].action_name = "z5"
        scn.roles[0].flag_0x54 = 1
        requirements = scene_actor_requirements(scn)
        self.assertIn(("230", "Z1"), requirements)
        self.assertNotIn(("230", "Z5"), requirements)
        triangle = (((0, 0, 0, 0, 0), (1, 0, 0, 0, 0), (0, 0, 1, 0, 0)), 0, 0)
        old = encode_scene_pack([triangle], [0] * (TEXTURE_SIZE * TEXTURE_SIZE), 1, [self.make_layer()],
            [((0, 0, 0), (1, 1, 1), 0, 1, 1, 0)], scn, self.make_lgt(), bytes(32))
        scn.roles[0].action_name = "Z1"
        sys.path.insert(0, str(PROJECT_ROOT / "tools"))
        from refresh_scene_progress import update_pack
        result = update_pack(old, scn, b"original Q09/cn02a SCN")
        packed = parse_pack(result)
        role = SCN_ROLE.unpack(bytes(packed.section(SectionType.SCENE_ROLES).data))
        strings = bytes(packed.section(SectionType.SCENE_STRINGS).data)
        self.assertEqual(strings[role[12]:].split(b"\0", 1)[0], b"Z1")
        self.assertEqual(SCN_INFO.unpack(bytes(packed.section(SectionType.SCENE_SCN_INFO).data))[6], len(strings))
        self.assertEqual(update_pack(result, scn, b"original Q09/cn02a SCN"), result)
        scn.roles[0].name = "231"
        scn.roles[0].action_name = "Z5"
        self.assertIn(("231", "Z5"), scene_actor_requirements(scn))

    def test_optional_progress_and_incremental_refresh(self) -> None:
        scn = self.make_scn()
        # Original authoring fixtures without new fields remain accepted.
        self.assertEqual(encode_scene_progress(scn), (b"", b""))
        scn.roles[0].flags = 2
        self.assertEqual(encode_scene_progress(scn), (b"", b""))
        scn.roles[0].monster_ids = (7301, 7304, 0)
        scn.roles[0].monster_count = 3
        scn.roles[0].monster_can_respawn = 1
        scn.roles[0].persistent_slot = 1024
        scn.nodes[0].node_type = 26
        scn.nodes[0].persistent_slot = 1023
        scn.nodes[0].element_type = 4
        scn.nodes[0].is_non_blocking = 1
        encounters, pickups = encode_scene_progress(scn)
        self.assertEqual(SCENE_ENCOUNTER.unpack(encounters), (11, 1024, 7301, 7304, 0, 3, 1, 0))
        self.assertEqual(SCENE_PICKUP.unpack(pickups), (1, 1023))
        triangle = (((0, 0, 0, 0, 0), (1, 0, 0, 0, 0), (0, 0, 1, 0, 0)), 0, 0)
        old = encode_scene_pack([triangle], [0] * (TEXTURE_SIZE * TEXTURE_SIZE), 1, [self.make_layer()],
            [((0, 0, 0), (1, 1, 1), 0, 1, 1, 0)], scn, self.make_lgt(), bytes(32))
        scn.roles[0].path_mode = 99
        scn.roles[0].flag_0x54 = 1
        sys.path.insert(0, str(PROJECT_ROOT / "tools"))
        from refresh_scene_progress import update_pack
        result = update_pack(old, scn, b"original SCN")
        packed = parse_pack(result)
        self.assertEqual(bytes(packed.section(SectionType.SCENE_ENCOUNTERS).data), encounters)
        self.assertEqual(bytes(packed.section(SectionType.SCENE_PICKUPS).data), pickups)
        role = SCN_ROLE.unpack(bytes(packed.section(SectionType.SCENE_ROLES).data))
        node = SCN_NODE.unpack(bytes(packed.section(SectionType.SCENE_NODES).data))
        self.assertEqual((role[8], role[13]), (99, 1))
        self.assertEqual(node[7], 17)  # Preserve non-blocking bit; append earth element.
        self.assertEqual(update_pack(result, scn, b"original SCN"), result)
        for section in parse_pack(old).sections:
            if section.type not in (SectionType.SCENE_ROLES, SectionType.SCENE_NODES,
                    SectionType.SCENE_ENCOUNTERS, SectionType.SCENE_PICKUPS):
                self.assertEqual(bytes(section.data), bytes(packed.section(section.type).data))

    def make_layer(self) -> SimpleNamespace:
        return SimpleNamespace(
            min_coord=(0.0, 100.0, 0.0),
            max_coord=(24.0, 120.0, 24.0),
            width=1,
            height=1,
            cells=(
                SimpleNamespace(
                    height=110.0,
                    distance_to_border=7,
                ),
            ),
        )

    def make_scn(self) -> SimpleNamespace:
        role = SimpleNamespace(
            index=11,
            flags=0,
            nav_layer=0,
            position_x=12.0,
            position_z=-20.0,
            facing_degrees=45.0,
            sce_proc_id=0,
            path_mode=1,
            move_speed=30,
            name="301",
            action_name="walk",
            flag_0x54=0,
            patrol_path=((12.0, 100.0, -20.0),),
        )
        node = SimpleNamespace(
            index=1,
            init_active=1,
            times=0,
            switch_state=0,
            node_type=23,
            nav_layer=0,
            trigger_type=0,
            is_non_blocking=0,
            save_state=0,
            position=(1.0, 2.0, 3.0),
            rotation_degrees=90.0,
            nav_trigger_min=(4, 5),
            nav_trigger_max=(6, 7),
            parameters=(8, 9, 10, 11, -1, 12),
            ladder_nav_coord1=(0, 0),
            ladder_nav_coord2=(0, 0),
            ladder_switch_layer=-1,
            sce_proc_id=88,
            linked_object_id=3,
            path=((1.0, 2.0, 3.0), (4.0, 5.0, 6.0)),
            name="gate.cvd",
            aabb_min=(-1.0, -2.0, -3.0),
            aabb_max=(1.0, 2.0, 3.0),
        )
        return SimpleNamespace(
            global_scene_index=2,
            is_night=False,
            skybox_id=0,
            roles=(role,),
            nodes=(node,),
        )

    def make_lgt(self) -> SimpleNamespace:
        return SimpleNamespace(
            lights=(
                SimpleNamespace(
                    position=(10.0, 20.0, 30.0),
                    color=(0.25, 0.5, 0.75),
                    light_type=1,
                    enabled=1,
                ),
            )
        )

    def test_world_scene_contains_sector_and_nav(self) -> None:
        triangle = (
            (
                (0, 100, 0, 0, 0),
                (12, 100, 0, 4096, 0),
                (0, 100, 12, 0, 4096),
            ),
            0,
            0,
        )
        data = encode_scene_pack(
            [triangle],
            [0] * (TEXTURE_SIZE * TEXTURE_SIZE),
            1,
            [self.make_layer()],
            [((0, 100, 0), (12, 105, 12), 0, 1, 1, 0)],
            self.make_scn(),
            self.make_lgt(),
            bytes(32),
            object_animations=(
                {
                    "object_id": 1,
                    "duration_ticks": 20,
                    "first_triangle": 0,
                    "triangle_count": 1,
                    "frames": (
                        ((0, 100, 0), (12, 100, 0), (0, 100, 12)),
                        ((0, 105, 0), (12, 105, 0), (0, 105, 12)),
                    ),
                },
            ),
            ski_path=((1, 2, 3), (4, 5, 6)),
            ski_rewards=(6019, 6029, 6017),
        )
        pack = parse_pack(data)
        self.assertEqual(pack.flags, 1)
        scene_info = SCENE_INFO.unpack(
            pack.section(SectionType.SCENE_INFO).data
        )
        self.assertEqual(scene_info[:2], (480, 272))
        self.assertEqual(scene_info[6], 851)
        self.assertEqual(
            pack.section(SectionType.SCENE_TRIANGLES).stride, 44
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_SECTORS).count, 1
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_SECTORS).stride, 24
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_NAV_CELLS).count, 1
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_ROLES).count, 1
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_NODES).count, 1
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_NODES).stride, 104
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_WAYPOINTS).count, 3
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_LIGHTS).count, 1
        )
        self.assertEqual(
            pack.section(
                SectionType.SCENE_OBJECT_ANIMATIONS
            ).stride,
            24,
        )
        self.assertEqual(
            pack.section(
                SectionType.SCENE_OBJECT_ANIMATION_VERTICES
            ).count,
            6,
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_SKI_PATH).stride, 8
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_SKI_PATH).count, 2
        )
        self.assertEqual(
            pack.section(SectionType.SCENE_SKI_REWARDS).count, 3
        )

    def test_sector_must_cover_every_triangle(self) -> None:
        triangle = (
            (
                (0, 0, 0, 0, 0),
                (1, 0, 0, 0, 0),
                (0, 0, 1, 0, 0),
            ),
            0,
            0,
        )
        with self.assertRaisesRegex(ValueError, "cover"):
            encode_scene_pack(
                [triangle, triangle],
                [0] * (TEXTURE_SIZE * TEXTURE_SIZE),
                1,
                [self.make_layer()],
                [((0, 0, 0), (1, 0, 1), 0, 1, 0xFFFF, 0)],
                self.make_scn(),
                self.make_lgt(),
                bytes(32),
            )

    def test_cold_weapon_node_encodes_loop_marker_and_auto_start(self) -> None:
        scn = self.make_scn()
        node = SimpleNamespace(**vars(scn.nodes[0]))
        node.node_type = 28
        node.parameters = (0, 0, 0, 0, 0, 0)
        scn.nodes = (node,)
        triangle = (
            ((0, 0, 0, 0, 0), (1, 0, 0, 0, 0), (0, 0, 1, 0, 0)),
            0,
            0,
        )
        pack = parse_pack(encode_scene_pack(
            [triangle],
            [0] * (TEXTURE_SIZE * TEXTURE_SIZE),
            1,
            [self.make_layer()],
            [((0, 0, 0), (1, 1, 1), 0, 1, 1, 0)],
            scn,
            self.make_lgt(),
            bytes(32),
            object_animations=(
                {
                    "object_id": 1,
                    "duration_ticks": 64,
                    "first_triangle": 0,
                    "triangle_count": 1,
                    "frames": (
                        ((0, 0, 0), (1, 0, 0), (0, 0, 1)),
                        ((0, 1, 0), (1, 1, 0), (0, 1, 1)),
                    ),
                    "contact_vertex": 1,
                    "collision_aabb": (
                        (-4.0, -5.0, -6.0),
                        (4.0, 5.0, 6.0),
                    ),
                },
            ),
        ))
        values = SCN_NODE.unpack_from(
            pack.section(SectionType.SCENE_NODES).data
        )
        self.assertEqual(values[2:5], (0xFE, 1, 28))
        self.assertEqual(
            values[27:33],
            tuple(value * 65536 for value in (-4, -5, -6, 4, 5, 6)),
        )
        animation = OBJECT_ANIMATION.unpack_from(
            pack.section(
                SectionType.SCENE_OBJECT_ANIMATIONS
            ).data
        )
        self.assertEqual(animation[3], 2)


if __name__ == "__main__":
    unittest.main()
