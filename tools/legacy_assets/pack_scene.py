"""Encode a PAL3 scene and its navigation grid into a .p3s pack."""

from __future__ import annotations

import math
import struct
from typing import Sequence

from pal3_pack import (
    MAGIC_SCENE,
    SectionPayload,
    SectionType,
    build_pack,
)
from pal3_ski import ski_course_events


LOGICAL_WIDTH = 480
LOGICAL_HEIGHT = 272
TEXTURE_SIZE = 128
HORIZONTAL_FOV_DEGREES = 24.05
SCENE_INFO = struct.Struct("<6I2i")
MAP_TRIANGLE = struct.Struct("<hhhii" + "hhhii" * 2 + "2B")
NAV_LAYER = struct.Struct("<4i4I")
NAV_CELL = struct.Struct("<hH")
SCENE_SECTOR = struct.Struct("<6h2I2H")
SCN_INFO = struct.Struct("<8I")
SCN_ROLE = struct.Struct("<4H3i8I")
SCENE_ENCOUNTER = struct.Struct("<HH3IBBH")
SCENE_PICKUP = struct.Struct("<HH")
SCN_NODE = struct.Struct("<8B4i4i6i2I2HI6i")
SCN_WAYPOINT = struct.Struct("<3i")
LIGHT_INFO = struct.Struct("<4I")
LIGHT = struct.Struct("<3h5H")
OBJECT_ANIMATION = struct.Struct("<4H4I")
OBJECT_ANIMATION_VERTEX = struct.Struct("<3h")
SKI_PATH_POINT = struct.Struct("<3h2B")


def _q16(value: float, label: str) -> int:
    result = round(value * 65536.0)
    if not -0x80000000 <= result <= 0x7FFFFFFF:
        raise ValueError(f"{label} does not fit Q16.16 s32: {value}")
    return result


def encode_scene_progress(scn: object) -> tuple[bytes, bytes]:
    encounters = b"".join(SCENE_ENCOUNTER.pack(
        role.index, role.persistent_slot, *role.monster_ids,
        role.monster_count, role.monster_can_respawn, 0,
    ) for role in scn.roles if role.flags == 2 and any(getattr(role, "monster_ids", ())))
    pickups = b"".join(SCENE_PICKUP.pack(node.index, getattr(node, "persistent_slot", 0))
        for node in scn.nodes if node.node_type in (24, 26))
    return encounters, pickups


def _s16(value: float, label: str) -> int:
    result = round(value)
    if not -32768 <= result <= 32767:
        raise ValueError(f"{label} does not fit s16: {value}")
    return result


def encode_role_hold_metadata(role: object) -> int:
    """Use the existing reserved word, so older 52-byte role records work."""
    height = getattr(role, "fixed_height", None)
    if height is None:
        return 0
    animated = getattr(role, "hold_animated", 0)
    if animated not in (0, 1):
        raise ValueError("SCN Hold animation flag must be 0 or 1")
    return 0x80000000 | (int(animated) << 16) | (
        _s16(float(height), "SCN fixed height") & 0xFFFF)


def _encode_scn(
    scn: object, object_animations: Sequence[object] = ()
) -> tuple[bytes, bytes, bytes, bytes, bytes]:
    strings = bytearray(b"\0")
    string_offsets = {"": 0}
    collision_aabbs = {
        int(animation["object_id"]): animation["collision_aabb"]
        for animation in object_animations
        if animation.get("collision_aabb") is not None
    }

    def add_string(value: str) -> int:
        cached = string_offsets.get(value)
        if cached is not None:
            return cached
        encoded = value.encode("utf-8")
        offset = len(strings)
        strings.extend(encoded)
        strings.append(0)
        string_offsets[value] = offset
        return offset

    role_bytes = bytearray()
    waypoint_bytes = bytearray()
    first_waypoint = 0
    for role in scn.roles:
        if role.nav_layer < 0 or role.nav_layer > 0xFFFF:
            raise ValueError("SCN role nav layer does not fit u16")
        if len(role.patrol_path) > 0xFFFF:
            raise ValueError("SCN role has too many patrol waypoints")
        role_bytes.extend(
            SCN_ROLE.pack(
                int(role.index),
                int(role.flags),
                int(role.nav_layer),
                len(role.patrol_path),
                _q16(float(role.position_x), "SCN role x"),
                _q16(float(role.position_z), "SCN role z"),
                _q16(float(role.facing_degrees), "SCN role facing"),
                int(role.sce_proc_id),
                int(role.path_mode),
                int(role.move_speed),
                first_waypoint,
                add_string(role.name),
                add_string(role.action_name),
                int(role.flag_0x54),
                encode_role_hold_metadata(role),
            )
        )
        for waypoint in role.patrol_path:
            waypoint_bytes.extend(
                SCN_WAYPOINT.pack(
                    _q16(float(waypoint[0]), "SCN waypoint x"),
                    _q16(float(waypoint[1]), "SCN waypoint y"),
                    _q16(float(waypoint[2]), "SCN waypoint z"),
                )
            )
        first_waypoint += len(role.patrol_path)

    node_bytes = bytearray()
    object_ids: set[int] = set()
    for node in scn.nodes:
        node_path = node.path
        if node.node_type == 43 and not node_path:
            node_path = (node.position,)
        object_id = int(node.index)
        if not 0 <= object_id <= 0xFF:
            raise ValueError("SCN object ID does not fit u8")
        if object_id in object_ids:
            raise ValueError(f"duplicate SCN object ID: {object_id}")
        object_ids.add(object_id)
        collision_aabb = collision_aabbs.get(object_id)
        if collision_aabb is None:
            aabb_minimum = node.aabb_min
            aabb_maximum = node.aabb_max
        else:
            if (
                len(collision_aabb) != 2
                or len(collision_aabb[0]) != 3
                or len(collision_aabb[1]) != 3
            ):
                raise ValueError("scene object collision AABB is invalid")
            aabb_minimum, aabb_maximum = collision_aabb
        node_bytes.extend(
            SCN_NODE.pack(
                object_id,
                int(node.init_active),
                0xFE if node.node_type == 28 else int(node.times),
                (
                    1 if node.node_type == 28 and node.parameters[0] == 0
                    else int(node.switch_state)
                ),
                int(node.node_type),
                int(node.nav_layer),
                int(node.trigger_type),
                (
                    (1 if int(node.is_non_blocking) else 0)
                    | (2 if int(node.save_state) else 0)
                    | ((int(getattr(node, "element_type", 0)) & 7) << 2)
                ),
                _q16(float(node.position[0]), "SCN node x"),
                _q16(float(node.position[1]), "SCN node y"),
                _q16(float(node.position[2]), "SCN node z"),
                _q16(float(node.rotation_degrees), "SCN node rotation"),
                *node.nav_trigger_min,
                *node.nav_trigger_max,
                *(int(value) for value in node.parameters),
                int(node.sce_proc_id),
                add_string(node.name),
                int(node.linked_object_id),
                len(node_path),
                first_waypoint,
                *(
                    _q16(float(value), "SCN node AABB")
                    for value in (*aabb_minimum, *aabb_maximum)
                ),
            )
        )
        for waypoint in node_path:
            waypoint_bytes.extend(
                SCN_WAYPOINT.pack(
                    _q16(float(waypoint[0]), "SCN node waypoint x"),
                    _q16(float(waypoint[1]), "SCN node waypoint y"),
                    _q16(float(waypoint[2]), "SCN node waypoint z"),
                )
            )
        first_waypoint += len(node_path)
    info = SCN_INFO.pack(
        int(scn.global_scene_index),
        1 if scn.is_night else 0,
        int(scn.skybox_id),
        len(scn.roles),
        len(scn.nodes),
        first_waypoint,
        len(strings),
        0,
    )
    return (
        info,
        bytes(role_bytes),
        bytes(node_bytes),
        bytes(waypoint_bytes),
        bytes(strings),
    )


def encode_scene_pack(
    triangles: Sequence[
        tuple[Sequence[tuple[int, int, int, int, int]], int, int]
    ],
    textures: Sequence[int],
    texture_count: int,
    nav_layers: Sequence[object],
    sectors: Sequence[
        tuple[
            tuple[int, int, int],
            tuple[int, int, int],
            int,
            int,
            int,
            int,
        ]
    ],
    scn: object,
    lgt: object,
    source_sha256: bytes,
    object_animations: Sequence[object] = (),
    ski_path: Sequence[tuple[int, int, int]] = (),
    ski_rewards: Sequence[int] = (),
) -> bytes:
    if not triangles:
        raise ValueError("scene has no triangles")
    if not 0 < texture_count <= 0xFF:
        raise ValueError("scene texture count must fit in u8")
    expected_texels = texture_count * TEXTURE_SIZE * TEXTURE_SIZE
    if len(textures) != expected_texels:
        raise ValueError(
            f"scene texture data has {len(textures)} texels, "
            f"expected {expected_texels}"
        )
    if not nav_layers:
        raise ValueError("scene has no NAV layers")
    if not sectors:
        raise ValueError("scene has no sectors")
    if scn is None:
        raise ValueError("scene has no SCN metadata")
    if lgt is None:
        raise ValueError("scene has no LGT metadata")
    if ski_path and len(ski_path) < 2:
        raise ValueError("ski path must contain at least two points")
    if len(ski_path) > 0xFFFF:
        raise ValueError("ski path has too many points")
    if ski_rewards and len(ski_rewards) != 3:
        raise ValueError("ski rewards must contain three item IDs")

    ski_path_bytes = bytearray()
    ski_events = ski_course_events(len(ski_path))
    for index, point in enumerate(ski_path):
        if len(point) != 3 or any(
            int(value) < -32768 or int(value) > 32767
            for value in point
        ):
            raise ValueError("ski path point does not fit three s16 values")
        other = ski_path[
            index + 1 if index + 1 < len(ski_path) else index - 1
        ]
        direction_sign = 1 if index + 1 < len(ski_path) else -1
        delta_x = (int(other[0]) - int(point[0])) * direction_sign
        delta_z = (int(other[2]) - int(point[2])) * direction_sign
        facing_index = round(
            math.atan2(delta_x, delta_z) * 8.0 / math.pi
        ) & 15
        ski_path_bytes.extend(SKI_PATH_POINT.pack(
            *(int(value) for value in point), facing_index,
            ski_events.get(index, 0)
        ))
    if any(
        int(item_id) <= 0 or int(item_id) > 0xFFFF
        for item_id in ski_rewards
    ):
        raise ValueError("ski reward item ID does not fit u16")
    ski_reward_bytes = struct.pack(
        f"<{len(ski_rewards)}H", *(int(value) for value in ski_rewards)
    )

    triangle_bytes = bytearray()
    for vertices, texture, flags in triangles:
        if len(vertices) != 3:
            raise ValueError("scene triangle does not have three vertices")
        if not 0 <= texture < texture_count:
            raise ValueError(f"scene texture index out of range: {texture}")
        if not 0 <= flags <= 0xFF:
            raise ValueError(f"scene triangle flags out of range: {flags}")
        flattened = [component for vertex in vertices for component in vertex]
        if len(flattened) != 15:
            raise ValueError("scene vertex layout is not x/y/z/u/v")
        triangle_bytes.extend(
            MAP_TRIANGLE.pack(*flattened, texture, flags)
        )

    texture_bytes = struct.pack(f"<{len(textures)}H", *textures)
    nav_layer_bytes = bytearray()
    nav_cell_bytes = bytearray()
    sector_bytes = bytearray()
    first_cell = 0
    for layer in nav_layers:
        width = int(layer.width)
        height = int(layer.height)
        cell_count = width * height
        if width <= 0 or height <= 0 or len(layer.cells) != cell_count:
            raise ValueError("NAV layer dimensions do not match its cells")
        step_x = (
            float(layer.max_coord[0]) - float(layer.min_coord[0])
        ) / (width + 1)
        step_z = (
            float(layer.max_coord[2]) - float(layer.min_coord[2])
        ) / (height + 1)
        if step_x <= 0.0 or step_z <= 0.0:
            raise ValueError("NAV layer has a non-positive cell size")
        nav_layer_bytes.extend(
            NAV_LAYER.pack(
                _q16(float(layer.min_coord[0]), "NAV origin x"),
                _q16(float(layer.min_coord[2]), "NAV origin z"),
                _q16(step_x, "NAV step x"),
                _q16(step_z, "NAV step z"),
                width,
                height,
                first_cell,
                cell_count,
            )
        )
        for cell in layer.cells:
            distance = int(cell.distance_to_border)
            if not 0 <= distance <= 0xFFFF:
                raise ValueError(
                    f"NAV distance does not fit u16: {distance}"
                )
            nav_cell_bytes.extend(
                NAV_CELL.pack(
                    _s16(float(cell.height), "NAV height"),
                    distance,
                )
            )
        first_cell += cell_count
    covered_triangles = 0
    triangle_object_ids = [0xFFFF] * len(triangles)
    for (
        minimum,
        maximum,
        first_triangle,
        triangle_count,
        object_id,
        flags,
    ) in sectors:
        if (
            len(minimum) != 3
            or len(maximum) != 3
            or first_triangle != covered_triangles
            or triangle_count <= 0
            or first_triangle + triangle_count > len(triangles)
            or not 0 <= object_id <= 0xFFFF
            or not 0 <= flags <= 0xFFFF
        ):
            raise ValueError("scene sectors are not contiguous and valid")
        bounds = (*minimum, *maximum)
        if any(
            value < -32768 or value > 32767 for value in bounds
        ):
            raise ValueError("scene sector bounds do not fit s16")
        sector_bytes.extend(
            SCENE_SECTOR.pack(
                *bounds,
                first_triangle,
                triangle_count,
                object_id,
                flags,
            )
        )
        triangle_object_ids[
            first_triangle:first_triangle + triangle_count
        ] = [object_id] * triangle_count
        covered_triangles += triangle_count
    if covered_triangles != len(triangles):
        raise ValueError("scene sectors do not cover every triangle")
    (
        scn_info_bytes,
        role_bytes,
        node_bytes,
        waypoint_bytes,
        scn_strings,
    ) = _encode_scn(scn, object_animations)
    animation_bytes = bytearray()
    animation_vertex_bytes = bytearray()
    animated_object_ids: set[int] = set()
    scene_object_ids = {int(node.index) for node in scn.nodes}
    animation_vertex_count = 0
    for animation in object_animations:
        object_id = int(animation["object_id"])
        duration_ticks = int(animation["duration_ticks"])
        first_triangle = int(animation["first_triangle"])
        triangle_count = int(animation["triangle_count"])
        frames = tuple(animation["frames"])
        frame_count = len(frames)
        if (
            object_id not in scene_object_ids
            or object_id in animated_object_ids
            or not 1 <= duration_ticks <= 0xFFFF
            or not 2 <= frame_count <= 0xFFFF
            or first_triangle < 0
            or triangle_count <= 0
            or first_triangle + triangle_count > len(triangles)
            or any(
                value != object_id
                for value in triangle_object_ids[
                    first_triangle:first_triangle + triangle_count
                ]
            )
        ):
            raise ValueError("scene object animation is invalid")
        frame_vertex_count = triangle_count * 3
        contact_vertex = animation.get("contact_vertex")
        encoded_contact_vertex = 0
        if contact_vertex is not None:
            contact_vertex = int(contact_vertex)
            if (
                contact_vertex < 0
                or contact_vertex >= frame_vertex_count
                or contact_vertex >= 0xFFFF
            ):
                raise ValueError(
                    "scene object animation contact vertex is invalid"
                )
            encoded_contact_vertex = contact_vertex + 1
        expected_vertex_count = frame_count * frame_vertex_count
        if expected_vertex_count > 0xFFFFFFFF:
            raise ValueError("scene object animation is too large")
        animated_object_ids.add(object_id)
        animation_bytes.extend(
            OBJECT_ANIMATION.pack(
                object_id,
                frame_count,
                duration_ticks,
                encoded_contact_vertex,
                first_triangle,
                triangle_count,
                animation_vertex_count,
                expected_vertex_count,
            )
        )
        for frame in frames:
            if len(frame) != frame_vertex_count:
                raise ValueError(
                    "scene object animation frame size is invalid"
                )
            for vertex in frame:
                if (
                    len(vertex) != 3
                    or any(
                        int(value) < -32768 or int(value) > 32767
                        for value in vertex
                    )
                ):
                    raise ValueError(
                        "scene object animation vertex is invalid"
                    )
                animation_vertex_bytes.extend(
                    OBJECT_ANIMATION_VERTEX.pack(
                        *(int(value) for value in vertex)
                    )
                )
        animation_vertex_count += expected_vertex_count
    light_bytes = bytearray()
    for light in lgt.lights:
        if not 0 <= int(light.light_type) <= 0xFFFF:
            raise ValueError("LGT light type does not fit u16")
        color_q8 = tuple(
            max(0, min(0xFFFF, round(float(value) * 256.0)))
            for value in light.color
        )
        light_bytes.extend(
            LIGHT.pack(
                *(
                    _s16(float(value), "LGT position")
                    for value in light.position
                ),
                *color_q8,
                int(light.light_type),
                1 if int(light.enabled) != 0 else 0,
            )
        )
    alpha_triangle_count = sum(
        1 for _vertices, _texture, flags in triangles if flags & 1
    )
    effect_placeholder_count = sum(
        1
        for node in scn.nodes
        if node.node_type == 17 or node.name.startswith("+")
    )
    light_info = LIGHT_INFO.pack(
        len(lgt.lights),
        alpha_triangle_count,
        effect_placeholder_count,
        0x18C3,
    )
    focal_length = round(
        (320 * LOGICAL_HEIGHT / 240)
        / (2.0 * math.tan(math.radians(HORIZONTAL_FOV_DEGREES) / 2.0))
    )
    info = SCENE_INFO.pack(
        LOGICAL_WIDTH,
        LOGICAL_HEIGHT,
        len(triangles),
        texture_count,
        TEXTURE_SIZE,
        TEXTURE_SIZE,
        focal_length,
        round(LOGICAL_HEIGHT * 0.54),
    )
    return build_pack(
        MAGIC_SCENE,
        [
            SectionPayload(
                SectionType.SCENE_INFO,
                info,
                count=1,
                stride=SCENE_INFO.size,
            ),
            SectionPayload(
                SectionType.SCENE_TRIANGLES,
                bytes(triangle_bytes),
                count=len(triangles),
                stride=MAP_TRIANGLE.size,
            ),
            SectionPayload(
                SectionType.SCENE_TEXTURES,
                texture_bytes,
                count=texture_count,
                stride=TEXTURE_SIZE * TEXTURE_SIZE * 2,
            ),
            SectionPayload(
                SectionType.SCENE_NAV_LAYERS,
                bytes(nav_layer_bytes),
                count=len(nav_layers),
                stride=NAV_LAYER.size,
            ),
            SectionPayload(
                SectionType.SCENE_NAV_CELLS,
                bytes(nav_cell_bytes),
                count=first_cell,
                stride=NAV_CELL.size,
            ),
            SectionPayload(
                SectionType.SCENE_SECTORS,
                bytes(sector_bytes),
                count=len(sectors),
                stride=SCENE_SECTOR.size,
            ),
            SectionPayload(
                SectionType.SCENE_SCN_INFO,
                scn_info_bytes,
                count=1,
                stride=SCN_INFO.size,
            ),
            SectionPayload(
                SectionType.SCENE_ROLES,
                role_bytes,
                count=len(scn.roles),
                stride=SCN_ROLE.size,
            ),
            SectionPayload(
                SectionType.SCENE_ENCOUNTERS,
                encode_scene_progress(scn)[0],
                count=len(encode_scene_progress(scn)[0]) // SCENE_ENCOUNTER.size,
                stride=SCENE_ENCOUNTER.size,
            ),
            SectionPayload(
                SectionType.SCENE_PICKUPS,
                encode_scene_progress(scn)[1],
                count=len(encode_scene_progress(scn)[1]) // SCENE_PICKUP.size,
                stride=SCENE_PICKUP.size,
            ),
            SectionPayload(
                SectionType.SCENE_NODES,
                node_bytes,
                count=len(scn.nodes),
                stride=SCN_NODE.size,
            ),
            SectionPayload(
                SectionType.SCENE_WAYPOINTS,
                waypoint_bytes,
                count=len(waypoint_bytes) // SCN_WAYPOINT.size,
                stride=SCN_WAYPOINT.size,
            ),
            SectionPayload(
                SectionType.SCENE_STRINGS,
                scn_strings,
                count=len(scn_strings),
                stride=1,
            ),
            SectionPayload(
                SectionType.SCENE_LIGHT_INFO,
                light_info,
                count=1,
                stride=LIGHT_INFO.size,
            ),
            SectionPayload(
                SectionType.SCENE_LIGHTS,
                bytes(light_bytes),
                count=len(lgt.lights),
                stride=LIGHT.size,
            ),
            SectionPayload(
                SectionType.SCENE_OBJECT_ANIMATIONS,
                bytes(animation_bytes),
                count=len(object_animations),
                stride=OBJECT_ANIMATION.size,
            ),
            SectionPayload(
                SectionType.SCENE_OBJECT_ANIMATION_VERTICES,
                bytes(animation_vertex_bytes),
                count=animation_vertex_count,
                stride=OBJECT_ANIMATION_VERTEX.size,
            ),
            SectionPayload(
                SectionType.SCENE_SKI_PATH,
                bytes(ski_path_bytes),
                count=len(ski_path),
                stride=SKI_PATH_POINT.size,
            ),
            SectionPayload(
                SectionType.SCENE_SKI_REWARDS,
                ski_reward_bytes,
                count=len(ski_rewards),
                stride=2,
            ),
        ],
        source_sha256,
        flags=1,
    )
