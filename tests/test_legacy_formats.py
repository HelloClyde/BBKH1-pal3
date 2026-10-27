from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path


PROJECT_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PROJECT_ROOT / "tools" / "legacy_assets"))

from pal3_formats import (  # noqa: E402
    SCN_HEADER_SIZE,
    SCN_NODE_SIZE,
    SCN_ROLE_SIZE,
    Reader,
    read_cvd,
    read_lgt,
    read_mov,
    read_msh,
    read_mv3,
    read_nav,
    read_pol,
    read_sce,
    read_scn,
)


def make_msh() -> bytes:
    name = b"root\0"
    identity3 = (
        1.0, 0.0, 0.0,
        0.0, 1.0, 0.0,
        0.0, 0.0, 1.0,
    )
    identity4 = (
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    )
    bone = bytearray(struct.pack("<ii", 0, len(name)))
    bone.extend(name)
    bone.extend(struct.pack("<3f", 0.0, 0.0, 0.0))
    bone.extend(struct.pack("<4f", 0.0, 0.0, 0.0, 1.0))
    bone.extend(struct.pack("<9f", *identity3))
    bone.extend(struct.pack("<f", 1.0))
    bone.extend(struct.pack("<16f", *identity4))
    bone.extend(struct.pack("<iii", 0, -1, 0))
    skeleton = struct.pack("<i", 1) + bone
    mesh_offset = 16 + len(skeleton)
    mesh = bytearray(struct.pack("<i", 1))
    mesh.extend(struct.pack("<6i", 0, 3, 1, 0, 0, 0x801))
    mesh.extend(
        struct.pack(
            "<9f",
            0.0, 0.0, 0.0,
            1.0, 0.0, 0.0,
            0.0, 1.0, 0.0,
        )
    )
    mesh.extend(bytes((1, 0, 255)) * 3)
    mesh.extend(struct.pack("<3i4H", 0, 1, 2, 0, 0, 0, 0))
    mesh.extend(
        struct.pack(
            "<12f",
            0.0, 0.0, 1.0, 0.0, 0.0, 0.0,
            0.0, 0.0, 0.0, 0.0, 1.0, 0.0,
        )
    )
    return (
        struct.pack("<4sIII", b"msh\0", 100, 16, mesh_offset)
        + skeleton
        + mesh
    )


def make_mov() -> bytes:
    name = b"root\0"
    identity3 = (
        1.0, 0.0, 0.0,
        0.0, 1.0, 0.0,
        0.0, 0.0, 1.0,
    )
    result = bytearray(
        struct.pack("<4sIfiii", b"anm\0", 100, 0.0, 1, 0, 0)
    )
    result.extend(struct.pack("<ii", 0, len(name)))
    result.extend(name)
    result.extend(struct.pack("<ii", 2, 0))
    for seconds, x in ((0.0, 0.0), (1.0, 2.0)):
        result.extend(struct.pack("<f3f4f9f", seconds, x, 0.0, 0.0,
                                  0.0, 0.0, 0.0, 1.0, *identity3))
    return bytes(result)


def make_sce_procedure(
    proc_id: int,
    name: str,
    local_variables: tuple[tuple[int, bytes], ...],
    code: bytes,
) -> bytes:
    raw_name = name.encode("gbk") + b"\0"
    result = bytearray(struct.pack("<IH", proc_id, len(raw_name)))
    result.extend(raw_name)
    result.extend(struct.pack("<H", len(local_variables)))
    for kind, payload in local_variables:
        result.extend(struct.pack("<BH", kind, len(payload)))
        result.extend(payload)
    result.extend(struct.pack("<I", len(code)))
    result.extend(code)
    return bytes(result)


def make_sce(
    procedures: tuple[
        tuple[int, str, tuple[tuple[int, bytes], ...], bytes], ...
    ],
) -> bytes:
    bodies = [
        make_sce_procedure(proc_id, name, local_variables, code)
        for proc_id, name, local_variables, code in procedures
    ]
    offset = 7 + len(procedures) * 72
    headers = bytearray()
    for (proc_id, name, _local_variables, _code), body in zip(
        procedures, bodies
    ):
        headers.extend(struct.pack("<II", proc_id, offset))
        headers.extend(name.encode("gbk").ljust(64, b"\0"))
        offset += len(body)
    return (
        b"SCE\0"
        + struct.pack("<BH", 1, len(procedures))
        + bytes(headers)
        + b"".join(bodies)
    )


def make_compact_sce(
    procedures: tuple[
        tuple[int, str, tuple[tuple[int, bytes], ...], bytes], ...
    ],
) -> bytes:
    bodies = [
        make_sce_procedure(proc_id, name, local_variables, code)
        for proc_id, name, local_variables, code in procedures
    ]
    offset = 7 + len(procedures) * 8
    headers = bytearray()
    for (proc_id, _name, _local_variables, _code), body in zip(
        procedures, bodies
    ):
        headers.extend(struct.pack("<II", proc_id, offset))
        offset += len(body)
    return (
        b"SCE\0"
        + struct.pack("<BH", 1, len(procedures))
        + bytes(headers)
        + b"".join(bodies)
    )


class ReaderTests(unittest.TestCase):
    def test_little_endian_and_sized_gbk_string(self) -> None:
        text = "景天".encode("gbk") + b"\0"
        reader = Reader(struct.pack("<I", 0x78563412) + struct.pack("<I", len(text)) + text)
        self.assertEqual(reader.u32(), 0x78563412)
        self.assertEqual(reader.sized_string(), "景天")

    def test_short_read_raises(self) -> None:
        with self.assertRaises(EOFError):
            Reader(b"\0").read(2)

    def test_bad_pol_magic_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "POLY"):
            read_pol(b"NOPE")

    def test_bad_mv3_magic_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "MV3"):
            read_mv3(b"NOPE")

    def test_cvd_static_mesh_is_read(self) -> None:
        data = bytearray(b"cvdf" + struct.pack("<I", 1))
        data.extend(struct.pack("<BiB", 1, 0, 0))
        data.extend(struct.pack("<iB", 0, 0))
        data.extend(struct.pack("<iB", 0, 0))
        data.extend(struct.pack("<fII", 1.0, 1, 3))
        data.extend(
            struct.pack(
                "<24f",
                0.0,
                0.0,
                0.0,
                1.0,
                0.0,
                1.0,
                2.0,
                3.0,
                1.0,
                0.0,
                0.0,
                1.0,
                0.0,
                4.0,
                5.0,
                6.0,
                0.0,
                1.0,
                0.0,
                1.0,
                0.0,
                7.0,
                8.0,
                9.0,
            )
        )
        data.extend(struct.pack("<fI", 0.0, 1))
        data.extend(struct.pack("<B4If", 0, 0, 0, 0, 0, 0.0))
        data.extend(b"stone.tga\0".ljust(64, b"\0"))
        data.extend(struct.pack("<I3H", 1, 0, 1, 2))
        data.extend(struct.pack("<16f", *([0.0] * 16)))
        data.extend(struct.pack("<I", 0))

        cvd = read_cvd(bytes(data))
        mesh = cvd.models[0].mesh
        self.assertIsNotNone(mesh)
        assert mesh is not None
        self.assertEqual(mesh.frames[0][0][:3], (1.0, 3.0, -2.0))
        self.assertEqual(mesh.frame_times, (0.0,))
        self.assertEqual(mesh.materials[0].texture_name, "stone.tga")
        self.assertEqual(mesh.materials[0].triangles, ((0, 1, 2),))
        self.assertEqual(cvd.duration, 0.0)

        struct.pack_into("<f", data, 36, float("nan"))
        normalized_mesh = read_cvd(bytes(data)).models[0].mesh
        self.assertIsNotNone(normalized_mesh)
        assert normalized_mesh is not None
        self.assertEqual(normalized_mesh.frames[0][0][3], 0.0)

        struct.pack_into("<f", data, 36, 0.0)
        struct.pack_into("<f", data, 36 + 5 * 4, float("nan"))
        with self.assertRaisesRegex(ValueError, "position"):
            read_cvd(bytes(data))

    def test_bad_cvd_magic_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "CVD"):
            read_cvd(b"NOPE")

    def test_lgt_light_is_read(self) -> None:
        transform = [0.0] * 16
        transform[12:15] = [12.5, 50.0, -20.0]
        transform[15] = 1.0
        data = bytearray(struct.pack("<I16f", 1, *transform))
        data.extend(struct.pack("<f3f", 0.0, 0.2, 0.3, 0.4))
        data.extend(struct.pack("<5I2I2I", *([0] * 5), 1, 1, 0, 0))
        data.extend(struct.pack("<2ff5f", 100.0, 200.0, 0.0, *([0.0] * 5)))
        lgt = read_lgt(bytes(data))
        self.assertEqual(lgt.lights[0].position, (12.5, 50.0, -20.0))
        self.assertAlmostEqual(lgt.lights[0].color[1], 0.3)
        self.assertEqual(lgt.lights[0].enabled, 1)

    def test_lgt_count_size_mismatch_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "size"):
            read_lgt(struct.pack("<I", 1))

    def test_sce_procedures_locals_and_code_are_read(self) -> None:
        data = make_sce(
            (
                (0, "全局变量声明", (), b""),
                (
                    101,
                    "A洞口进入",
                    ((1, b"\0\0\0\0"), (7, b"abc")),
                    b"\x3f\0\0\0",
                ),
            )
        )
        sce = read_sce(data)
        self.assertEqual(sce.version, 1)
        self.assertEqual(
            tuple(header.proc_id for header in sce.headers), (0, 101)
        )
        self.assertEqual(sce.procedures[1].name, "A洞口进入")
        self.assertEqual(sce.procedures[1].local_variables[0].kind, 1)
        self.assertEqual(
            sce.procedures[1].local_variables[1].payload, b"abc"
        )
        self.assertEqual(sce.procedures[1].code, b"\x3f\0\0\0")

    def test_compact_subgame_sce_headers_are_read(self) -> None:
        data = make_compact_sce(
            (
                (0, "全局变量声明", (), b""),
                (1001, "当铺建成后的对话", (), b"\x01\0\0\0"),
            )
        )
        sce = read_sce(data)
        self.assertEqual(
            tuple((header.proc_id, header.name) for header in sce.headers),
            ((0, "全局变量声明"), (1001, "当铺建成后的对话")),
        )
        self.assertTrue(sce.compact)
        self.assertEqual(sce.procedures[1].code, b"\x01\0\0\0")

    def test_sce_duplicate_procedure_id_is_rejected(self) -> None:
        data = make_sce(((7, "one", (), b""), (7, "two", (), b"")))
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            read_sce(data)

    def test_sce_bad_procedure_offset_is_rejected(self) -> None:
        data = bytearray(make_sce(((7, "one", (), b""),)))
        struct.pack_into("<I", data, 11, len(data) + 1)
        with self.assertRaisesRegex(ValueError, "outside"):
            read_sce(bytes(data))

    def test_sce_bad_code_size_is_rejected(self) -> None:
        data = bytearray(make_sce(((7, "one", (), b"\x00\x00"),)))
        code_size_offset = 7 + 72 + 4 + 2 + len(b"one\0") + 2
        struct.pack_into("<I", data, code_size_offset, 3)
        with self.assertRaisesRegex(ValueError, "size mismatch"):
            read_sce(bytes(data))

    def test_sce_bad_magic_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "SCE"):
            read_sce(b"NOPE\1\0\0")

    def test_msh_skeleton_mesh_and_skinning_data_are_read(self) -> None:
        msh = read_msh(make_msh())
        self.assertEqual(len(msh.bones), 1)
        self.assertEqual(msh.bones[0].bone_id, 0)
        self.assertEqual(msh.bones[0].parent_id, -1)
        self.assertEqual(len(msh.meshes[0].vertices), 3)
        self.assertEqual(msh.meshes[0].vertices[1].position, (1.0, 0.0, 0.0))
        self.assertEqual(msh.meshes[0].vertices[1].influences, ((0, 255),))
        self.assertEqual(msh.meshes[0].faces[0].indices, (0, 1, 2))

    def test_mov_tracks_and_authoritative_duration_are_read(self) -> None:
        mov = read_mov(make_mov())
        self.assertEqual(mov.duration, 1.0)
        self.assertEqual(len(mov.tracks), 1)
        self.assertEqual(mov.tracks[0].bone_name, "root")
        self.assertEqual(
            mov.tracks[0].key_frames[1].translation,
            (2.0, 0.0, 0.0),
        )

    def test_msh_and_mov_bad_magic_are_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "MSH"):
            read_msh(b"NOPE")
        with self.assertRaisesRegex(ValueError, "MOV"):
            read_mov(b"NOPE")

    def test_nav_v1_grid_is_read(self) -> None:
        cells = struct.pack("<fI", 120.25, 3) + struct.pack(
            "<fI", 121.5, 0
        )
        layer = struct.pack(
            "<6fII",
            24.0,
            200.0,
            12.0,
            0.0,
            100.0,
            0.0,
            2,
            1,
        ) + cells
        trailing_offset = 14 + len(layer)
        data = (
            b"NAV\0"
            + struct.pack("<BBII", 1, 1, 14, trailing_offset)
            + layer
        )
        nav = read_nav(data)
        self.assertEqual(nav.version, 1)
        self.assertEqual((nav.layers[0].width, nav.layers[0].height), (2, 1))
        self.assertEqual(nav.layers[0].cells[0].distance_to_border, 3)
        self.assertEqual(nav.layers[0].cells[1].height, 121.5)

    def test_nav_bad_offsets_are_rejected(self) -> None:
        data = b"NAV\0" + struct.pack("<BBII", 2, 1, 99, 99)
        with self.assertRaisesRegex(ValueError, "offsets"):
            read_nav(data)

    def test_scn_role_node_and_patrol_are_read(self) -> None:
        role_offset = SCN_HEADER_SIZE
        node_offset = role_offset + SCN_ROLE_SIZE
        data = bytearray(node_offset + SCN_NODE_SIZE)
        struct.pack_into(
            "<4sHHIHI",
            data,
            0,
            b"SCN\0",
            1,
            1,
            role_offset,
            1,
            node_offset,
        )
        data[18:21] = b"M01"
        data[50:51] = b"1"
        data[82:83] = b"1"
        struct.pack_into("<III", data, 114, 2, 1, 7)

        role = role_offset
        struct.pack_into("<BB", data, role, 11, 3)
        data[role + 2 : role + 5] = b"301"
        struct.pack_into(
            "<fIffIII",
            data,
            role + 68,
            45.0,
            0,
            12.5,
            -20.0,
            1,
            99,
            123,
        )
        data[role + 100 : role + 104] = b"walk"
        struct.pack_into("<II", data, role + 128, 0x102, 2)
        struct.pack_into(
            "<6f",
            data,
            role + 136,
            12.5,
            100.0,
            -20.0,
            24.0,
            101.0,
            -30.0,
        )
        struct.pack_into("<I", data, role + 336, 30)
        struct.pack_into("<f", data, role + 0x60, -173.0)
        struct.pack_into("<I", data, role + 0x14c, 1)

        node = node_offset
        struct.pack_into("<4B", data, node, 1, 1, 0, 0)
        data[node + 4 : node + 12] = b"gate.cvd"
        struct.pack_into(
            "<3ff4i4B4ii",
            data,
            node + 40,
            1.0,
            2.0,
            3.0,
            90.0,
            4,
            5,
            6,
            7,
            23,
            0,
            0,
            0,
            8,
            9,
            10,
            11,
            -1,
        )
        struct.pack_into("<I", data, node + 128, 88)
        struct.pack_into("<i", data, node + 132, 2)
        struct.pack_into(
            "<6f",
            data,
            node + 136,
            1.0,
            2.0,
            3.0,
            4.0,
            5.0,
            6.0,
        )
        struct.pack_into("<H", data, node + 328, 7)
        struct.pack_into(
            "<6f",
            data,
            node + 364,
            -1.0,
            -2.0,
            -3.0,
            1.0,
            2.0,
            3.0,
        )

        scn = read_scn(bytes(data))
        self.assertEqual((scn.cpk_name, scn.scene_name), ("M01", "1"))
        self.assertEqual(scn.roles[0].name, "301")
        self.assertEqual(scn.roles[0].path_mode, 99)
        self.assertEqual(scn.roles[0].fixed_height, -173.0)
        self.assertEqual(scn.roles[0].hold_animated, 1)
        self.assertEqual(scn.roles[0].move_speed, 30)
        self.assertEqual(scn.roles[0].monster_count, 2)
        self.assertEqual(scn.roles[0].monster_can_respawn, 1)
        self.assertEqual(len(scn.roles[0].patrol_path), 2)
        self.assertEqual(scn.roles[0].patrol_path[1][2], -30.0)
        self.assertEqual(scn.nodes[0].name, "gate.cvd")
        self.assertEqual(scn.nodes[0].nav_trigger_max, (6, 7))
        self.assertEqual(scn.nodes[0].sce_proc_id, 88)
        self.assertEqual(scn.nodes[0].linked_object_id, 7)
        self.assertEqual(
            scn.nodes[0].path,
            ((1.0, 2.0, 3.0), (4.0, 5.0, 6.0)),
        )

    def test_scn_inconsistent_ranges_are_rejected(self) -> None:
        data = bytearray(SCN_HEADER_SIZE)
        struct.pack_into(
            "<4sHHIHI",
            data,
            0,
            b"SCN\0",
            1,
            1,
            SCN_HEADER_SIZE,
            0,
            SCN_HEADER_SIZE,
        )
        with self.assertRaisesRegex(ValueError, "ranges"):
            read_scn(bytes(data))


if __name__ == "__main__":
    unittest.main()
