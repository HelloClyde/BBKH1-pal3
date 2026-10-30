#!/usr/bin/env python3
"""Generate an untracked real-scene PAL3 benchmark from a licensed install."""

from __future__ import annotations

import argparse
import hashlib
import io
import math
from pathlib import Path

from PIL import Image

from pal3_formats import (
    CpkArchive,
    LzoDecoder,
    read_cvd,
    read_mov,
    read_msh,
    read_mv3,
    read_pol,
)


SCREEN_WIDTH = 240
SCREEN_HEIGHT = 320
MAP_TEXTURE_SIZE = 128
ROLE_TEXTURE_SIZE = 256
# Keep encoded normalized UVs identical to the 32/64 pixel legacy packs:
# four times as many texels, one quarter as many fractional units per texel.
UV_SCALE = 32
ALPHA_KEY = 0xF81F
NEAR_PLANE = 30.0
VERTICAL_FOV_DEGREES = 55.0
COLD_WEAPON_FRAME_COUNT = 17
COLD_WEAPON_DURATION_TICKS = 64
COLD_WEAPON_SWORD_SWING_DEGREES = 35.0

# This is a real street-level view inside M01/1. The selected SCN contains
# actors near (676, 120, -918), so the benchmark puts Jing Tian there.
CAMERA_EYE = (1120.0, 500.0, -250.0)
CAMERA_TARGET = (650.0, 150.0, -900.0)
ROLE_POSITION = (676.0, 120.0, -918.0)
ROLE_YAW_DEGREES = -35.0


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--install",
        type=Path,
        required=True,
        help="explicit path to the user's licensed PAL3 installation",
    )
    parser.add_argument("--lzo", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    return parser.parse_args()


def locate_install(explicit: Path | None) -> Path:
    if explicit is None:
        raise SystemExit(
            "An explicit licensed PAL3 install is required; pass --install "
            "with the directory selected by the user."
        )
    install = explicit.resolve()
    if not install.is_dir():
        raise SystemExit(f"PAL3 install directory does not exist: {install}")
    required = (
        install / "basedata" / "basedata.cpk",
        install / "scene" / "M01.cpk",
    )
    missing = [path for path in required if not path.is_file()]
    if missing:
        raise SystemExit(
            "Selected PAL3 install is incomplete; missing: "
            + ", ".join(str(path) for path in missing)
        )
    return install


def locate_lzo(explicit: Path | None) -> Path:
    if explicit:
        result = explicit.resolve()
        if not result.is_file():
            raise SystemExit(f"LZO library does not exist: {result}")
        return result
    repo_root = Path(__file__).resolve().parents[2]
    candidates = [
        Path(r"C:\msys64\ucrt64\bin\liblzo2-2.dll"),
        Path(r"C:\msys64\mingw64\bin\liblzo2-2.dll"),
        Path(r"C:\msys64\clang64\bin\liblzo2-2.dll"),
        repo_root / "tmp" / "pal3_lzo.dll",
    ]
    for path in candidates:
        if path.is_file():
            return path
    raise SystemExit(
        "An LZO2 DLL is required to read the licensed CPK files. "
        "Install MSYS2 lzo2 or pass --lzo with liblzo2-2.dll."
    )


def sub(first, second):
    return tuple(first[index] - second[index] for index in range(3))


def dot(first, second):
    return sum(first[index] * second[index] for index in range(3))


def cross(first, second):
    return (
        first[1] * second[2] - first[2] * second[1],
        first[2] * second[0] - first[0] * second[2],
        first[0] * second[1] - first[1] * second[0],
    )


def normalize(value):
    length = math.sqrt(dot(value, value))
    return tuple(component / length for component in value)


CAMERA_FORWARD = normalize(sub(CAMERA_TARGET, CAMERA_EYE))
CAMERA_RIGHT = normalize(cross(CAMERA_FORWARD, (0.0, 1.0, 0.0)))
CAMERA_UP = cross(CAMERA_RIGHT, CAMERA_FORWARD)
FOCAL_LENGTH = (
    SCREEN_HEIGHT
    * 0.5
    / math.tan(math.radians(VERTICAL_FOV_DEGREES) * 0.5)
)
SCREEN_CENTER_Y = SCREEN_HEIGHT * 0.54


def to_camera(vertex) -> tuple[float, float, float]:
    delta = sub(vertex, CAMERA_EYE)
    return (
        dot(delta, CAMERA_RIGHT),
        dot(delta, CAMERA_UP),
        dot(delta, CAMERA_FORWARD),
    )


def project(camera_vertex):
    x, y, z = camera_vertex
    if z <= NEAR_PLANE:
        return None
    return (
        SCREEN_WIDTH * 0.5 + x * FOCAL_LENGTH / z,
        SCREEN_CENTER_Y - y * FOCAL_LENGTH / z,
        z,
    )


def clamp_s16(value: int, label: str) -> int:
    if value < -32768 or value > 32767:
        raise ValueError(f"{label} does not fit s16: {value}")
    return value


def quantize_uv(
    values: list[float], texture_size: int
) -> list[int]:
    # UVs can use large integer offsets for wrapping. Subtracting one common
    # integer preserves every slope while keeping the fixed-point values small.
    shift = round(sum(values) / len(values))
    result = [
        round((value - shift) * texture_size * UV_SCALE)
        for value in values
    ]
    return [clamp_s16(value, "texture coordinate") for value in result]


def quantize_uv_s32(
    values: list[float], texture_size: int
) -> list[int]:
    shift = round(sum(values) / len(values))
    result = [
        round((value - shift) * texture_size * UV_SCALE)
        for value in values
    ]
    for value in result:
        if value < -0x80000000 or value > 0x7FFFFFFF:
            raise ValueError(
                f"texture coordinate does not fit s32: {value}"
            )
    return result


def texture_basename(name: str, suffix: str) -> str:
    base = name.replace("\\", "/").rsplit("/", 1)[-1]
    return str(Path(base).with_suffix(suffix)).lower()


def rgb565_texture(
    source: Image.Image, width: int, height: int
) -> list[int]:
    image = source.convert("RGBA").resize(
        (width, height), Image.Resampling.LANCZOS
    )
    result = []
    pixel_data = getattr(image, "get_flattened_data", image.getdata)()
    for red, green, blue, alpha in pixel_data:
        if alpha < 128:
            result.append(ALPHA_KEY)
            continue
        color = ((red & 0xF8) << 8) | ((green & 0xFC) << 3) | (blue >> 3)
        # Reserve one unlikely color as the alpha-test key.
        result.append(0xF81E if color == ALPHA_KEY else color)
    return result


def missing_texture(size: int) -> list[int]:
    return [
        0xF81E if ((x // 4) ^ (y // 4)) & 1 else 0x0010
        for y in range(size)
        for x in range(size)
    ]


def emit_u16_array(name: str, values: list[int], columns: int = 12) -> str:
    lines = [f"const u16 {name}[{len(values)}] = {{"]
    for start in range(0, len(values), columns):
        chunk = ", ".join(
            f"0x{value:04x}u" for value in values[start : start + columns]
        )
        lines.append(f"    {chunk},")
    lines.append("};")
    return "\n".join(lines)


def build_map(scene: CpkArchive, digest):
    pol_data = scene.read("1/1.pol")
    digest.update(pol_data)
    meshes = read_pol(pol_data)
    selected = []
    for mesh in meshes:
        for material in mesh.materials:
            texture_name = (
                material.texture_names[-1]
                if material.texture_names
                else ""
            )
            for indices in material.triangles:
                vertices = [mesh.vertices[index] for index in indices]
                camera_vertices = [to_camera(vertex[:3]) for vertex in vertices]
                screen = [project(vertex) for vertex in camera_vertices]
                if any(point is None for point in screen):
                    continue
                if (
                    max(point[0] for point in screen) < 0
                    or min(point[0] for point in screen) >= SCREEN_WIDTH
                    or max(point[1] for point in screen) < 0
                    or min(point[1] for point in screen) >= SCREEN_HEIGHT
                ):
                    continue
                area = abs(
                    (screen[1][0] - screen[0][0])
                    * (screen[2][1] - screen[0][1])
                    - (screen[2][0] - screen[0][0])
                    * (screen[1][1] - screen[0][1])
                )
                if area < 0.08:
                    continue
                u_values = quantize_uv(
                    [vertex[3] for vertex in vertices], MAP_TEXTURE_SIZE
                )
                v_values = quantize_uv(
                    [vertex[4] for vertex in vertices], MAP_TEXTURE_SIZE
                )
                packed_vertices = []
                for index, camera_vertex in enumerate(camera_vertices):
                    packed_vertices.append(
                        (
                            clamp_s16(round(camera_vertex[0]), "map x"),
                            clamp_s16(round(camera_vertex[1]), "map y"),
                            clamp_s16(round(camera_vertex[2]), "map z"),
                            u_values[index],
                            v_values[index],
                        )
                    )
                selected.append(
                    (area, texture_name.lower(), packed_vertices)
                )

    selected.sort(key=lambda item: item[0], reverse=True)
    texture_names = []
    texture_indices = {}
    triangles = []
    for _area, texture_name, vertices in selected:
        if texture_name not in texture_indices:
            texture_indices[texture_name] = len(texture_names)
            texture_names.append(texture_name)
        triangles.append((vertices, texture_indices[texture_name]))

    textures = []
    for texture_name in texture_names:
        if not texture_name:
            textures.extend(missing_texture(MAP_TEXTURE_SIZE))
            continue
        archive_name = "1/" + texture_basename(texture_name, ".dds")
        try:
            texture_data = scene.read(archive_name)
            digest.update(texture_data)
            image = Image.open(io.BytesIO(texture_data))
            textures.extend(
                rgb565_texture(
                    image, MAP_TEXTURE_SIZE, MAP_TEXTURE_SIZE
                )
            )
        except (FileNotFoundError, OSError):
            textures.extend(missing_texture(MAP_TEXTURE_SIZE))
    return triangles, textures, texture_names


def transform_pol_vertex(
    vertex: tuple[float, float, float, float, float],
    position: tuple[float, float, float],
    rotation_degrees: float,
) -> tuple[float, float, float, float, float]:
    """Apply an SCN node's Y-axis transform to one POL vertex."""
    radians = math.radians(rotation_degrees)
    cosine = math.cos(radians)
    sine = math.sin(radians)
    local_x, local_y, local_z, u, v = vertex
    return (
        position[0] + local_x * cosine + local_z * sine,
        position[1] + local_y,
        position[2] - local_x * sine + local_z * cosine,
        u,
        v,
    )


def _quaternion_conjugate(
    quaternion: tuple[float, float, float, float]
) -> tuple[float, float, float, float]:
    return (
        -quaternion[0],
        -quaternion[1],
        -quaternion[2],
        quaternion[3],
    )


def _quaternion_rotate(
    position: tuple[float, float, float],
    quaternion: tuple[float, float, float, float],
) -> tuple[float, float, float]:
    qx, qy, qz, qw = quaternion
    px, py, pz = position
    dot_uv = qx * px + qy * py + qz * pz
    dot_uu = qx * qx + qy * qy + qz * qz
    cross_x = qy * pz - qz * py
    cross_y = qz * px - qx * pz
    cross_z = qx * py - qy * px
    common = qw * qw - dot_uu
    return (
        2.0 * dot_uv * qx + common * px + 2.0 * qw * cross_x,
        2.0 * dot_uv * qy + common * py + 2.0 * qw * cross_y,
        2.0 * dot_uv * qz + common * pz + 2.0 * qw * cross_z,
    )


def _apply_cvd_node_transform(
    position: tuple[float, float, float], node
) -> tuple[float, float, float]:
    result = _quaternion_rotate(
        position, _quaternion_conjugate(node.scale_orientation)
    )
    result = tuple(
        result[index] * node.scale[index] for index in range(3)
    )
    result = _quaternion_rotate(result, node.scale_orientation)
    result = _quaternion_rotate(result, node.rotation)
    result = tuple(
        component * node.scale_factor for component in result
    )
    return tuple(
        result[index] + node.position[index] for index in range(3)
    )


def _sample_cvd_vector(keys, seconds):
    if seconds <= keys[0].time:
        return keys[0].value
    if seconds >= keys[-1].time:
        return keys[-1].value
    upper = 1
    while upper < len(keys) and keys[upper].time < seconds:
        upper += 1
    first = keys[upper - 1]
    second = keys[upper]
    span = second.time - first.time
    amount = 0.0 if span <= 0.0 else (seconds - first.time) / span
    return tuple(
        first.value[index] +
        (second.value[index] - first.value[index]) * amount
        for index in range(3)
    )


def _sample_cvd_rotation(keys, seconds):
    if seconds <= keys[0].time:
        return keys[0].value
    if seconds >= keys[-1].time:
        return keys[-1].value
    upper = 1
    while upper < len(keys) and keys[upper].time < seconds:
        upper += 1
    first = keys[upper - 1]
    second = keys[upper]
    span = second.time - first.time
    amount = 0.0 if span <= 0.0 else (seconds - first.time) / span
    return _quaternion_slerp(first.value, second.value, amount)


def _sample_cvd_scale(keys, seconds):
    if seconds <= keys[0].time:
        return keys[0].scale, keys[0].orientation
    if seconds >= keys[-1].time:
        return keys[-1].scale, keys[-1].orientation
    upper = 1
    while upper < len(keys) and keys[upper].time < seconds:
        upper += 1
    first = keys[upper - 1]
    second = keys[upper]
    span = second.time - first.time
    amount = 0.0 if span <= 0.0 else (seconds - first.time) / span
    scale = tuple(
        first.scale[index] +
        (second.scale[index] - first.scale[index]) * amount
        for index in range(3)
    )
    orientation = _quaternion_slerp(
        first.orientation, second.orientation, amount
    )
    return scale, orientation


def _apply_cvd_node_transform_at(
    position: tuple[float, float, float], node, seconds: float
) -> tuple[float, float, float]:
    node_position = _sample_cvd_vector(
        node.position_keys, seconds
    )
    node_rotation = _sample_cvd_rotation(
        node.rotation_keys, seconds
    )
    node_scale, scale_orientation = _sample_cvd_scale(
        node.scale_keys, seconds
    )
    result = _quaternion_rotate(
        position, _quaternion_conjugate(scale_orientation)
    )
    result = tuple(
        result[index] * node_scale[index] for index in range(3)
    )
    result = _quaternion_rotate(result, scale_orientation)
    result = _quaternion_rotate(result, node_rotation)
    result = tuple(
        component * node.scale_factor for component in result
    )
    return tuple(
        result[index] + node_position[index] for index in range(3)
    )


def _sample_cvd_mesh_vertex(mesh, vertex_index: int, seconds: float):
    if len(mesh.frames) == 1 or seconds <= mesh.frame_times[0]:
        return mesh.frames[0][vertex_index]
    if seconds >= mesh.frame_times[-1]:
        return mesh.frames[-1][vertex_index]
    upper = 1
    while (
        upper < len(mesh.frame_times)
        and mesh.frame_times[upper] < seconds
    ):
        upper += 1
    first_time = mesh.frame_times[upper - 1]
    second_time = mesh.frame_times[upper]
    span = second_time - first_time
    amount = 0.0 if span <= 0.0 else (
        seconds - first_time
    ) / span
    first = mesh.frames[upper - 1][vertex_index]
    second = mesh.frames[upper][vertex_index]
    return tuple(
        first[index] + (second[index] - first[index]) * amount
        for index in range(5)
    )


def transform_cvd_vertex_at(
    vertex, transform_chain, scn_node, seconds: float
):
    position = tuple(vertex[:3])
    for model_node in reversed(transform_chain):
        position = _apply_cvd_node_transform_at(
            position, model_node, seconds
        )
    return transform_pol_vertex(
        (*position, vertex[3], vertex[4]),
        scn_node.position,
        scn_node.rotation_degrees,
    )


def transform_cvd_vertex(vertex, transform_chain, scn_node):
    """Transform a first-frame CVD vertex through hierarchy and SCN."""
    position = tuple(vertex[:3])
    for model_node in reversed(transform_chain):
        position = _apply_cvd_node_transform(position, model_node)
    return transform_pol_vertex(
        (*position, vertex[3], vertex[4]),
        scn_node.position,
        scn_node.rotation_degrees,
    )


def build_cold_weapon_animation(
    node,
    first_triangle: int,
    triangle_count: int,
    base_positions,
):
    """Bake retail type-28 sword/pillar motion into ordinary P3S frames."""
    if node.node_type != 28 or triangle_count <= 0:
        return None
    if len(base_positions) != triangle_count * 3:
        raise ValueError("cold-weapon triangle map is inconsistent")
    subtype = int(node.parameters[0])
    rise = int(node.parameters[1])
    if rise <= 0:
        rise = 120
    rise = min(rise, 400)
    pivot_x, pivot_y, _pivot_z = node.position
    contact_vertex = min(
        range(len(base_positions)),
        key=lambda index: (
            base_positions[index][1],
            abs(base_positions[index][0] - pivot_x) +
            abs(base_positions[index][2] - _pivot_z),
            index,
        ),
    )
    collision_minimum = tuple(
        min(position[index] for position in base_positions) -
        node.position[index]
        for index in range(3)
    )
    collision_maximum = tuple(
        max(position[index] for position in base_positions) -
        node.position[index]
        for index in range(3)
    )
    frames = []
    for frame_index in range(COLD_WEAPON_FRAME_COUNT):
        phase = 2.0 * math.pi * frame_index / (
            COLD_WEAPON_FRAME_COUNT - 1
        )
        if subtype == 0:
            angle = math.radians(
                COLD_WEAPON_SWORD_SWING_DEGREES * math.sin(phase)
            )
            sine = math.sin(angle)
            cosine = math.cos(angle)
            frame = tuple(
                (
                    clamp_s16(
                        round(
                            pivot_x +
                            (position[0] - pivot_x) * cosine -
                            (position[1] - pivot_y) * sine
                        ),
                        "cold-weapon sword x",
                    ),
                    clamp_s16(
                        round(
                            pivot_y +
                            (position[0] - pivot_x) * sine +
                            (position[1] - pivot_y) * cosine
                        ),
                        "cold-weapon sword y",
                    ),
                    position[2],
                )
                for position in base_positions
            )
        else:
            offset_y = round((1.0 - math.cos(phase)) * rise / 2.0)
            frame = tuple(
                (
                    position[0],
                    clamp_s16(
                        position[1] + offset_y,
                        "cold-weapon pillar y",
                    ),
                    position[2],
                )
                for position in base_positions
            )
        frames.append(frame)
    return {
        "object_id": int(node.index),
        "duration_ticks": COLD_WEAPON_DURATION_TICKS,
        "first_triangle": first_triangle,
        "triangle_count": triangle_count,
        "frames": tuple(frames),
        # The target cannot afford to scan thousands of animated vertices
        # for each trap every tick.  Preserve one lowest centre-line vertex
        # plus the authored mesh bounds so sword capsules and hammer AABBs
        # can follow the exact baked frame in constant time.
        "contact_vertex": contact_vertex,
        "collision_aabb": (collision_minimum, collision_maximum),
    }


def build_world_map(
    scene: CpkArchive,
    digest,
    scene_nodes=(),
    base_data: CpkArchive | None = None,
    subscene: str = "1",
    map_directory: str | None = None,
    map_name: str | None = None,
    animated_object_ids=(),
    include_base=True,
    visible_cvd_types=None,
    base_object_directory="object",
    strict_textures=False,
):
    """Build base world geometry plus visible SCN POL/CVD objects."""
    texture_names = []
    texture_sources = []
    texture_indices = {}
    triangles = []
    sectors = []
    static_pol_instances = 0
    static_cvd_instances = 0
    object_animations = []
    animated_object_ids = frozenset(
        int(value) for value in animated_object_ids
    )

    def register_texture(
        texture_name: str,
        archive: CpkArchive,
        archive_label: str,
        directory: str,
    ) -> int:
        original_name = (
            texture_name.replace("\\", "/").rsplit("/", 1)[-1].lower()
        )
        if not original_name:
            key = ("missing",)
            candidates = ()
        else:
            key = (archive_label, directory, original_name)
            dds_name = texture_basename(original_name, ".dds")
            candidates = tuple(dict.fromkeys((
                f"{directory}/{dds_name}",
                f"{directory}/{original_name}",
            )))
        cached = texture_indices.get(key)
        if cached is not None:
            return cached
        index = len(texture_names)
        texture_indices[key] = index
        texture_names.append(":".join(key))
        texture_sources.append((archive, candidates))
        return index

    def append_meshes(
        meshes,
        node=None,
        object_id=0xFFFF,
        archive: CpkArchive = scene,
        archive_label: str = "scene",
        directory: str | None = None,
    ) -> None:
        if directory is None:
            directory = map_directory
        object_first_triangle = len(triangles)
        animation_base_positions = []
        for mesh in meshes:
            first_triangle = len(triangles)
            sector_vertices = []
            for material in mesh.materials:
                texture_name = (
                    material.texture_names[-1]
                    if material.texture_names
                    else ""
                ).lower()
                texture_index = register_texture(
                    texture_name,
                    archive,
                    archive_label,
                    directory,
                )
                flags = 1 if material.use_alpha else 0
                for indices in material.triangles:
                    vertices = [
                        mesh.vertices[index] for index in indices
                    ]
                    if node is not None:
                        vertices = [
                            transform_pol_vertex(
                                vertex,
                                node.position,
                                node.rotation_degrees,
                            )
                            for vertex in vertices
                        ]
                    texture_coordinates = [
                        component
                        for vertex in vertices
                        for component in vertex[3:5]
                    ]
                    if any(
                        not math.isfinite(value) or abs(value) > 10000.0
                        for value in texture_coordinates
                    ):
                        continue
                    u_values = quantize_uv_s32(
                        [vertex[3] for vertex in vertices],
                        MAP_TEXTURE_SIZE,
                    )
                    v_values = quantize_uv_s32(
                        [vertex[4] for vertex in vertices],
                        MAP_TEXTURE_SIZE,
                    )
                    packed_vertices = []
                    for index, vertex in enumerate(vertices):
                        world = tuple(
                            clamp_s16(
                                round(value), "map world coordinate"
                            )
                            for value in vertex[:3]
                        )
                        sector_vertices.append(world)
                        if node is not None and node.node_type == 28:
                            animation_base_positions.append(world)
                        packed_vertices.append(
                            (
                                world[0],
                                world[1],
                                world[2],
                                u_values[index],
                                v_values[index],
                            )
                        )
                    triangles.append(
                        (packed_vertices, texture_index, flags)
                    )
            triangle_count = len(triangles) - first_triangle
            if triangle_count:
                sectors.append(
                    (
                        (
                            min(vertex[0] for vertex in sector_vertices),
                            min(vertex[1] for vertex in sector_vertices),
                            min(vertex[2] for vertex in sector_vertices),
                        ),
                        (
                            max(vertex[0] for vertex in sector_vertices),
                            max(vertex[1] for vertex in sector_vertices),
                            max(vertex[2] for vertex in sector_vertices),
                        ),
                        first_triangle,
                        triangle_count,
                        object_id,
                        0,
                    )
                )
        animation = build_cold_weapon_animation(
            node,
            object_first_triangle,
            len(triangles) - object_first_triangle,
            animation_base_positions,
        ) if node is not None else None
        if animation is not None:
            object_animations.append(animation)
            positions = tuple(
                position
                for frame in animation["frames"]
                for position in frame
            )
            minimum = tuple(
                min(position[index] for position in positions)
                for index in range(3)
            )
            maximum = tuple(
                max(position[index] for position in positions)
                for index in range(3)
            )
            for sector_index, sector in enumerate(sectors):
                if (
                    sector[4] == object_id and
                    sector[2] >= object_first_triangle
                ):
                    sectors[sector_index] = (
                        minimum,
                        maximum,
                        *sector[2:],
                    )

    def append_cvd_models(
        cvd,
        scn_node,
        archive: CpkArchive,
        archive_label: str,
        directory: str,
        object_id: int,
    ) -> None:
        object_first_triangle = len(triangles)
        animation_triangles = []

        def visit(model_node, ancestors) -> None:
            transform_chain = ancestors + (model_node,)
            mesh = model_node.mesh
            if mesh is not None and mesh.frames:
                first_triangle = len(triangles)
                sector_vertices = []
                for material in mesh.materials:
                    texture_index = register_texture(
                        material.texture_name,
                        archive,
                        archive_label,
                        directory,
                    )
                    for indices in material.triangles:
                        vertices = [
                            transform_cvd_vertex_at(
                                _sample_cvd_mesh_vertex(
                                    mesh, index, 0.0
                                ),
                                transform_chain,
                                scn_node,
                                0.0,
                            )
                            for index in indices
                        ]
                        u_values = quantize_uv_s32(
                            [vertex[3] for vertex in vertices],
                            MAP_TEXTURE_SIZE,
                        )
                        v_values = quantize_uv_s32(
                            [vertex[4] for vertex in vertices],
                            MAP_TEXTURE_SIZE,
                        )
                        packed_vertices = []
                        for vertex_index, vertex in enumerate(vertices):
                            world = tuple(
                                clamp_s16(
                                    round(value),
                                    "CVD world coordinate",
                                )
                                for value in vertex[:3]
                            )
                            sector_vertices.append(world)
                            packed_vertices.append(
                                (
                                    world[0],
                                    world[1],
                                    world[2],
                                    u_values[vertex_index],
                                    v_values[vertex_index],
                                )
                            )
                        # PAL3 CVD props use alpha-test fallback even when
                        # their texture is fully opaque.
                        triangles.append(
                            (packed_vertices, texture_index, 1)
                        )
                        animation_triangles.append(
                            (mesh, indices, transform_chain)
                        )
                triangle_count = len(triangles) - first_triangle
                if triangle_count:
                    sectors.append(
                        (
                            (
                                min(v[0] for v in sector_vertices),
                                min(v[1] for v in sector_vertices),
                                min(v[2] for v in sector_vertices),
                            ),
                            (
                                max(v[0] for v in sector_vertices),
                                max(v[1] for v in sector_vertices),
                                max(v[2] for v in sector_vertices),
                            ),
                            first_triangle,
                            triangle_count,
                            object_id,
                            0,
                        )
                    )
            for child in model_node.children:
                visit(child, transform_chain)

        for root in cvd.models:
            visit(root, ())
        object_triangle_count = len(triangles) - object_first_triangle
        if (
            object_id not in animated_object_ids
            or cvd.duration <= 0.0
            or object_triangle_count == 0
        ):
            return
        if len(animation_triangles) != object_triangle_count:
            raise ValueError("CVD animation triangle map is inconsistent")
        frame_count = max(
            2, math.ceil(cvd.duration * 15.0 - 1.0e-5) + 1
        )
        animation_frames = []
        all_positions = []
        for frame_index in range(frame_count):
            seconds = (
                cvd.duration
                if frame_index == frame_count - 1
                else min(cvd.duration, frame_index / 15.0)
            )
            frame_positions = []
            for mesh, indices, transform_chain in animation_triangles:
                for vertex_index in indices:
                    vertex = _sample_cvd_mesh_vertex(
                        mesh, vertex_index, seconds
                    )
                    transformed = transform_cvd_vertex_at(
                        vertex,
                        transform_chain,
                        scn_node,
                        seconds,
                    )
                    world = tuple(
                        clamp_s16(
                            round(value),
                            "CVD animation world coordinate",
                        )
                        for value in transformed[:3]
                    )
                    frame_positions.append(world)
                    all_positions.append(world)
            animation_frames.append(tuple(frame_positions))
        duration_ticks = max(
            1, math.ceil(cvd.duration * 30.0 - 1.0e-5)
        )
        object_animations.append(
            {
                "object_id": object_id,
                "duration_ticks": duration_ticks,
                "first_triangle": object_first_triangle,
                "triangle_count": object_triangle_count,
                "frames": tuple(animation_frames),
                # SCN commonly leaves the authored AABB empty for animated
                # CVD props.  Preserve the closed, first-frame bounds in
                # object-local coordinates so the target can keep a closed
                # type-23 gate collidable without scanning every sector.
                "collision_aabb": (
                    tuple(
                        min(position[index] for position in animation_frames[0]) -
                        scn_node.position[index]
                        for index in range(3)
                    ),
                    tuple(
                        max(position[index] for position in animation_frames[0]) -
                        scn_node.position[index]
                        for index in range(3)
                    ),
                ),
            }
        )
        minimum = tuple(
            min(position[index] for position in all_positions)
            for index in range(3)
        )
        maximum = tuple(
            max(position[index] for position in all_positions)
            for index in range(3)
        )
        object_end_triangle = (
            object_first_triangle + object_triangle_count
        )
        for sector_index, sector in enumerate(sectors):
            if (
                sector[4] != object_id
                or sector[2] < object_first_triangle
                or sector[2] >= object_end_triangle
            ):
                continue
            sectors[sector_index] = (
                tuple(
                    min(sector[0][index], minimum[index])
                    for index in range(3)
                ),
                tuple(
                    max(sector[1][index], maximum[index])
                    for index in range(3)
                ),
                *sector[2:],
            )

    if (
        not subscene
        or not subscene.isascii()
        or not subscene.replace("_", "").isalnum()
    ):
        raise ValueError(f"invalid PAL3 subscene name: {subscene!r}")
    if map_directory is None:
        map_directory = subscene
    if map_name is None:
        map_name = subscene
    if (
        any(
            not part
            or not part.isascii()
            or not part.replace("_", "").isalnum()
            for part in map_directory.split("/")
        )
        or not map_name.isascii()
        or not map_name.replace("_", "").isalnum()
    ):
        raise ValueError(
            f"invalid PAL3 map path: {map_directory!r}/{map_name!r}"
        )
    if include_base:
        pol_data = scene.read(f"{map_directory}/{map_name}.pol")
        digest.update(pol_data)
        append_meshes(read_pol(pol_data))

    for node in scene_nodes:
        object_id = int(node.index)
        normalized_name = node.name.replace("\\", "/").lstrip("/")
        if not normalized_name.lower().endswith(".pol"):
            continue
        if any(part in {"", ".", ".."} for part in normalized_name.split("/")):
            raise ValueError(
                f"invalid SCN static POL path: {node.name!r}"
            )
        if normalized_name.startswith("_"):
            archive = scene
            archive_label = "scene"
            directory = map_directory
        else:
            if base_data is None:
                raise ValueError(
                    "basedata archive is required for object POL"
                )
            archive = base_data
            archive_label = "basedata"
            directory = base_object_directory
        node_pol_data = archive.read(
            f"{directory}/{normalized_name}"
        )
        digest.update(node_pol_data)
        append_meshes(
            read_pol(node_pol_data),
            node,
            object_id=object_id,
            archive=archive,
            archive_label=archive_label,
            directory=(directory+"/"+normalized_name.rsplit("/",1)[0]
                       if "/" in normalized_name else directory),
        )
        static_pol_instances += 1

    invisible_cvd_types = {17, 25, 37, 43} - set(visible_cvd_types or ())
    for node in scene_nodes:
        object_id = int(node.index)
        normalized_name = node.name.replace("\\", "/").lstrip("/")
        if (
            not normalized_name.lower().endswith(".cvd")
            or node.node_type in invisible_cvd_types
        ):
            continue
        if any(part in {"", ".", ".."} for part in normalized_name.split("/")):
            raise ValueError(
                f"invalid SCN static CVD path: {node.name!r}"
            )
        if normalized_name.startswith("_"):
            archive = scene
            archive_label = "scene"
            directory = map_directory
        else:
            if base_data is None:
                raise ValueError(
                    "basedata archive is required for object CVD"
                )
            archive = base_data
            archive_label = "basedata"
            directory = base_object_directory
        cvd_data = archive.read(f"{directory}/{normalized_name}")
        digest.update(cvd_data)
        append_cvd_models(
            read_cvd(cvd_data),
            node,
            archive,
            archive_label,
            (directory+"/"+normalized_name.rsplit("/",1)[0]
             if "/" in normalized_name else directory),
            object_id,
        )
        static_cvd_instances += 1

    textures = []
    for archive, candidates in texture_sources:
        if not candidates:
            textures.extend(missing_texture(MAP_TEXTURE_SIZE))
            continue
        texture_data = None
        for candidate in candidates:
            try:
                texture_data = archive.read(candidate)
                break
            except FileNotFoundError:
                continue
        if texture_data is None:
            if strict_textures:
                raise FileNotFoundError("Missing model texture: "+", ".join(candidates))
            textures.extend(missing_texture(MAP_TEXTURE_SIZE))
            continue
        try:
            digest.update(texture_data)
            image = Image.open(io.BytesIO(texture_data))
            textures.extend(
                rgb565_texture(
                    image, MAP_TEXTURE_SIZE, MAP_TEXTURE_SIZE
                )
            )
        except OSError:
            if strict_textures:
                raise
            textures.extend(missing_texture(MAP_TEXTURE_SIZE))
    return (
        triangles,
        textures,
        texture_names,
        sectors,
        static_pol_instances,
        static_cvd_instances,
        object_animations,
    )


def convert_mv3_geometry(mv3):
    if not mv3.models:
        raise ValueError("MV3 actor has no meshes")
    frame_count = len(mv3.models[0].frames)
    if frame_count == 0 or any(
        len(model.frames) != frame_count for model in mv3.models
    ):
        raise ValueError("MV3 actor mesh frame counts do not match")
    frames = []
    for frame_index in range(frame_count):
        frame = []
        for model in mv3.models:
            for source_x, source_y, source_z in model.frames[frame_index]:
                x = source_x * 0.01562
                y = source_y * 0.01562
                z = source_z * 0.01562
                frame.append(
                    tuple(
                        clamp_s16(
                            round(value), "role local coordinate"
                        )
                        for value in (x, y, z)
                    )
                )
        frames.append(frame)

    triangles = []
    vertex_base = 0
    for model in mv3.models:
        for triangle in model.triangles:
            vertex_indices, texcoord_indices = triangle[:2]
            material_id = triangle[2] if len(triangle) >= 3 else 0
            if all(
                index < len(model.texcoords)
                for index in texcoord_indices
            ):
                texcoords = [
                    model.texcoords[index]
                    for index in texcoord_indices
                ]
            elif (
                material_id < len(
                    getattr(mv3, "texture_names", ())
                )
                and not mv3.texture_names[material_id]
            ):
                texcoords = [(0.0, 0.0)] * 3
            else:
                raise ValueError(
                    "MV3 textured triangle has an out-of-range "
                    "texture coordinate"
                )
            u_values = quantize_uv_s32(
                [value[0] for value in texcoords], ROLE_TEXTURE_SIZE
            )
            # MV3 stores V against the opposite texture origin from the
            # packed RGB565 actor textures consumed by the renderer.
            v_values = quantize_uv_s32(
                [-value[1] for value in texcoords], ROLE_TEXTURE_SIZE
            )
            triangles.append(
                [
                    (
                        vertex_base + vertex_indices[index],
                        u_values[index],
                        v_values[index],
                        material_id,
                    )
                    for index in range(3)
                ]
            )
        vertex_base += len(model.frames[0])
    if vertex_base > 0xffff:
        raise ValueError("MV3 actor has too many merged vertices")
    return frames, triangles


def convert_pol_actor_geometry(meshes, normalize_ground=True):
    """Merge a static POL model into one actor frame.

    POL mini-game models use ordinary world-unit coordinates rather than the
    1/64-unit fixed coordinates stored by MV3.  The rowing boat is authored
    below its local origin, so the optional normalization moves its lowest
    vertex to local Y=0 before quantization.
    """
    if not meshes or not any(mesh.vertices for mesh in meshes):
        raise ValueError("POL actor has no vertices")
    minimum_y = min(
        vertex[1]
        for mesh in meshes
        for vertex in mesh.vertices
    )
    y_offset = -minimum_y if normalize_ground else 0.0
    frame = []
    triangles = []
    texture_names = []
    texture_indices = {}
    vertex_base = 0
    for mesh in meshes:
        for vertex in mesh.vertices:
            frame.append(
                (
                    clamp_s16(
                        round(vertex[0]), "POL actor local x"
                    ),
                    clamp_s16(
                        round(vertex[1] + y_offset),
                        "POL actor local y",
                    ),
                    clamp_s16(
                        round(vertex[2]), "POL actor local z"
                    ),
                )
            )
        for material in mesh.materials:
            texture_name = (
                material.texture_names[-1]
                if material.texture_names
                else ""
            ).lower()
            texture_index = texture_indices.get(texture_name)
            if texture_index is None:
                texture_index = len(texture_names)
                texture_indices[texture_name] = texture_index
                texture_names.append(texture_name)
            for indices in material.triangles:
                vertices = [mesh.vertices[index] for index in indices]
                u_values = quantize_uv_s32(
                    [vertex[3] for vertex in vertices],
                    ROLE_TEXTURE_SIZE,
                )
                v_values = quantize_uv_s32(
                    [vertex[4] for vertex in vertices],
                    ROLE_TEXTURE_SIZE,
                )
                triangles.append(
                    [
                        (
                            vertex_base + indices[index],
                            u_values[index],
                            v_values[index],
                            texture_index,
                        )
                        for index in range(3)
                    ]
                )
        vertex_base += len(mesh.vertices)
    if vertex_base > 0xFFFF:
        raise ValueError("POL actor has too many merged vertices")
    return [frame], triangles, texture_names


def _matrix_identity():
    return (
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    )


def _matrix_multiply(first, second):
    return tuple(
        sum(
            first[row * 4 + inner] * second[inner * 4 + column]
            for inner in range(4)
        )
        for row in range(4)
        for column in range(4)
    )


def _matrix_transform_point(matrix, point):
    x, y, z = point
    return (
        matrix[0] * x + matrix[1] * y + matrix[2] * z + matrix[3],
        matrix[4] * x + matrix[5] * y + matrix[6] * z + matrix[7],
        matrix[8] * x + matrix[9] * y + matrix[10] * z + matrix[11],
    )


def _quaternion_normalize(rotation):
    length = math.sqrt(sum(value * value for value in rotation))
    if not math.isfinite(length) or length < 1.0e-12:
        raise ValueError("actor bone has an invalid quaternion")
    return tuple(value / length for value in rotation)


def _matrix_from_pose(translation, rotation):
    x, y, z, w = _quaternion_normalize(rotation)
    xx, yy, zz = x * x, y * y, z * z
    xy, xz, yz = x * y, x * z, y * z
    wx, wy, wz = w * x, w * y, w * z
    return (
        1.0 - 2.0 * (yy + zz),
        2.0 * (xy - wz),
        2.0 * (xz + wy),
        translation[0],
        2.0 * (xy + wz),
        1.0 - 2.0 * (xx + zz),
        2.0 * (yz - wx),
        translation[1],
        2.0 * (xz - wy),
        2.0 * (yz + wx),
        1.0 - 2.0 * (xx + yy),
        translation[2],
        0.0,
        0.0,
        0.0,
        1.0,
    )


def _matrix_inverse_rigid(matrix):
    result = (
        matrix[0], matrix[4], matrix[8], 0.0,
        matrix[1], matrix[5], matrix[9], 0.0,
        matrix[2], matrix[6], matrix[10], 0.0,
        0.0, 0.0, 0.0, 1.0,
    )
    translation = _matrix_transform_point(
        result,
        (-matrix[3], -matrix[7], -matrix[11]),
    )
    return (
        result[0], result[1], result[2], translation[0],
        result[4], result[5], result[6], translation[1],
        result[8], result[9], result[10], translation[2],
        0.0, 0.0, 0.0, 1.0,
    )


def _quaternion_slerp(first, second, amount):
    first = _quaternion_normalize(first)
    second = _quaternion_normalize(second)
    cosine = sum(first[index] * second[index] for index in range(4))
    if cosine < 0.0:
        second = tuple(-value for value in second)
        cosine = -cosine
    cosine = min(1.0, max(-1.0, cosine))
    if cosine > 0.9995:
        return _quaternion_normalize(
            tuple(
                first[index] +
                (second[index] - first[index]) * amount
                for index in range(4)
            )
        )
    angle = math.acos(cosine)
    sine = math.sin(angle)
    first_weight = math.sin((1.0 - amount) * angle) / sine
    second_weight = math.sin(amount * angle) / sine
    return tuple(
        first[index] * first_weight + second[index] * second_weight
        for index in range(4)
    )


def _sample_mov_track(track, seconds):
    keys = track.key_frames
    if not keys:
        return None
    if seconds <= keys[0].seconds:
        return keys[0].translation, keys[0].rotation
    if seconds >= keys[-1].seconds:
        return keys[-1].translation, keys[-1].rotation
    upper = 1
    while upper < len(keys) and keys[upper].seconds < seconds:
        upper += 1
    first = keys[upper - 1]
    second = keys[upper]
    span = second.seconds - first.seconds
    amount = 0.0 if span <= 0.0 else (seconds - first.seconds) / span
    translation = tuple(
        first.translation[index] +
        (second.translation[index] - first.translation[index]) * amount
        for index in range(3)
    )
    rotation = _quaternion_slerp(
        first.rotation, second.rotation, amount
    )
    return translation, rotation


def convert_legacy_actor_geometry(msh, mov, sample_rate=15.0):
    if not msh.bones or not msh.meshes:
        raise ValueError("MSH actor has no skeleton or meshes")
    bones = {bone.bone_id: bone for bone in msh.bones}
    tracks = {track.bone_id: track for track in mov.tracks}
    unknown_tracks = sorted(set(tracks) - set(bones))
    if unknown_tracks:
        raise ValueError(
            f"MOV references unknown MSH bones: {unknown_tracks}"
        )

    ordered_bones = []
    pending = set(bones)
    while pending:
        previous_count = len(pending)
        for bone_id in tuple(pending):
            parent_id = bones[bone_id].parent_id
            if parent_id < 0 or parent_id in {item.bone_id for item in ordered_bones}:
                ordered_bones.append(bones[bone_id])
                pending.remove(bone_id)
        if len(pending) == previous_count:
            raise ValueError("MSH bone hierarchy has a cycle or missing parent")

    bind_to_model = {}
    for bone in ordered_bones:
        parent = (
            _matrix_identity()
            if bone.parent_id < 0
            else bind_to_model[bone.parent_id]
        )
        bind_to_model[bone.bone_id] = _matrix_multiply(
            parent,
            _matrix_from_pose(bone.translation, bone.rotation),
        )
    inverse_bind = {
        bone_id: _matrix_inverse_rigid(matrix)
        for bone_id, matrix in bind_to_model.items()
    }

    if not math.isfinite(sample_rate) or sample_rate <= 0.0:
        raise ValueError(f"Invalid actor sample rate: {sample_rate}")
    frame_count = max(
        1, math.ceil(mov.duration * sample_rate - 1.0e-6)
    )
    frames = []
    for frame_index in range(frame_count):
        seconds = frame_index / sample_rate
        pose_to_model = {}
        for bone in ordered_bones:
            sampled = _sample_mov_track(
                tracks[bone.bone_id], seconds
            ) if bone.bone_id in tracks else None
            translation, rotation = (
                sampled
                if sampled is not None
                else (bone.translation, bone.rotation)
            )
            parent = (
                _matrix_identity()
                if bone.parent_id < 0
                else pose_to_model[bone.parent_id]
            )
            pose_to_model[bone.bone_id] = _matrix_multiply(
                parent,
                _matrix_from_pose(translation, rotation),
            )
        skinning = {
            bone_id: _matrix_multiply(
                pose_to_model[bone_id], inverse_bind[bone_id]
            )
            for bone_id in bones
        }
        frame = []
        for mesh in msh.meshes:
            for vertex in mesh.vertices:
                if not vertex.influences:
                    raise ValueError("MSH actor vertex has no bone influence")
                bone_id = vertex.influences[0][0]
                transformed = _matrix_transform_point(
                    skinning[bone_id], vertex.position
                )
                frame.append(
                    tuple(
                        clamp_s16(
                            round(value), "legacy actor local coordinate"
                        )
                        for value in transformed
                    )
                )
        frames.append(frame)

    triangles = []
    vertex_base = 0
    for mesh in msh.meshes:
        for face in mesh.faces:
            u_values = quantize_uv_s32(
                [value[0] for value in face.u], ROLE_TEXTURE_SIZE
            )
            v_values = quantize_uv_s32(
                [value[0] for value in face.v], ROLE_TEXTURE_SIZE
            )
            triangles.append(
                [
                    (
                        vertex_base + face.indices[index],
                        u_values[index],
                        v_values[index],
                        mesh.material_id,
                    )
                    for index in range(3)
                ]
            )
        vertex_base += len(mesh.vertices)
    if vertex_base > 0xFFFF:
        raise ValueError("MSH actor has too many merged vertices")
    return frames, triangles


def build_role_from_legacy_path(
    base_data: CpkArchive,
    digest,
    role_id: str,
    action: str,
):
    role_directory = f"role/{role_id}".lower()
    msh_data = base_data.read(f"{role_directory}/{role_id}.msh")
    mov_data = base_data.read(f"{role_directory}/{action}.mov")
    texture_data = base_data.read(f"{role_directory}/{role_id}.tga")
    digest.update(msh_data)
    digest.update(mov_data)
    digest.update(texture_data)
    mov = read_mov(mov_data)
    frames, triangles = convert_legacy_actor_geometry(
        read_msh(msh_data), mov
    )
    texture = rgb565_texture(
        Image.open(io.BytesIO(texture_data)),
        ROLE_TEXTURE_SIZE,
        ROLE_TEXTURE_SIZE,
    )
    duration_ticks = max(1, math.ceil(mov.duration * 30.0))
    return frames, triangles, [texture], duration_ticks


def build_role_from_path(
    base_data: CpkArchive,
    digest,
    mv3_path: str,
    texture_path: str | None = None,
):
    normalized_path = mv3_path.replace("\\", "/").lower()
    mv3_data = base_data.read(normalized_path)
    mv3 = read_mv3(mv3_data)
    if not mv3.texture_names:
        raise ValueError(
            f"The selected MV3 actor has no textures: {mv3_path}"
        )
    if texture_path is not None and len(mv3.texture_names) != 1:
        raise ValueError(
            "An explicit MV3 texture override requires a "
            f"single-material actor: {mv3_path}"
        )
    role_directory = normalized_path.rsplit("/", 1)[0]
    digest.update(mv3_data)
    textures = []
    for material_index, texture_name in enumerate(
        mv3.texture_names
    ):
        if not texture_name:
            if material_index >= len(mv3.material_colors):
                raise ValueError(
                    f"MV3 material color is missing: {mv3_path}"
                )
            color = tuple(
                max(0, min(255, round(component * 255)))
                for component in mv3.material_colors[
                    material_index
                ]
            )
            textures.append(
                rgb565_texture(
                    Image.new("RGBA", (1, 1), color),
                    ROLE_TEXTURE_SIZE,
                    ROLE_TEXTURE_SIZE,
                )
            )
            continue
        normalized_texture_path = (
            texture_path.replace("\\", "/").lower()
            if texture_path is not None
            else role_directory + "/" +
                texture_basename(texture_name, ".tga")
        )
        if normalized_texture_path not in base_data.entries:
            dds_path = (
                normalized_texture_path.rsplit(".", 1)[0] + ".dds"
            )
            if dds_path in base_data.entries:
                normalized_texture_path = dds_path
        texture_data = base_data.read(normalized_texture_path)
        digest.update(texture_data)
        textures.append(
            rgb565_texture(
                Image.open(io.BytesIO(texture_data)),
                ROLE_TEXTURE_SIZE,
                ROLE_TEXTURE_SIZE,
            )
        )
    frames, triangles = convert_mv3_geometry(mv3)
    duration_ticks = max(
        1, (mv3.duration_gamebox_ticks + 159) // 160
    )
    return frames, triangles, textures, duration_ticks


def build_role_from_pol_path(
    base_data: CpkArchive,
    digest,
    pol_path: str,
):
    normalized_path = pol_path.replace("\\", "/").lower()
    pol_data = base_data.read(normalized_path)
    digest.update(pol_data)
    frames, triangles, texture_names = convert_pol_actor_geometry(
        read_pol(pol_data)
    )
    role_directory = normalized_path.rsplit("/", 1)[0]
    textures = []
    for texture_name in texture_names:
        if not texture_name:
            textures.append(missing_texture(ROLE_TEXTURE_SIZE))
            continue
        texture_path = (
            role_directory + "/" +
            texture_basename(texture_name, ".tga")
        )
        texture_data = base_data.read(texture_path)
        digest.update(texture_data)
        textures.append(
            rgb565_texture(
                Image.open(io.BytesIO(texture_data)),
                ROLE_TEXTURE_SIZE,
                ROLE_TEXTURE_SIZE,
            )
        )
    return frames, triangles, textures, 1


def build_role(base_data: CpkArchive, digest):
    return build_role_from_path(
        base_data, digest, "role/101/j01.mv3"
    )


def emit_assets(
    output: Path,
    map_triangles,
    map_textures,
    map_texture_names,
    role_frames,
    role_triangles,
    role_texture,
    digest,
) -> None:
    map_lines = ["const pal3_map_triangle_t g_pal3_map_triangles[] = {"]
    for vertices, texture in map_triangles:
        vertex_text = ", ".join(
            "{ " + ", ".join(str(value) for value in vertex) + " }"
            for vertex in vertices
        )
        map_lines.append(
            f"    {{ {{ {vertex_text} }}, {texture}u, 0u }},"
        )
    map_lines.append("};")

    frame_lines = ["const pal3_vec3_t g_pal3_role_frames[] = {"]
    for frame in role_frames:
        for vertex in frame:
            frame_lines.append(
                "    { " + ", ".join(str(value) for value in vertex) + " },"
            )
    frame_lines.append("};")

    role_triangle_lines = [
        "const pal3_role_triangle_t g_pal3_role_triangles[] = {"
    ]
    for triangle in role_triangles:
        corner_text = ", ".join(
            "{ " + ", ".join(str(value) for value in corner) + " }"
            for corner in triangle
        )
        role_triangle_lines.append(f"    {{ {{ {corner_text} }} }},")
    role_triangle_lines.append("};")

    total = len(map_triangles)
    load_counts = [
        min(1024, total),
        min(2048, total),
        min(3072, total),
        total,
    ]
    sections = [
        '#include "pal3_asset.h"',
        "\n".join(map_lines),
        f"const u32 g_pal3_map_triangle_count = {total}u;",
        "const u32 g_pal3_map_load_counts[PAL3_LOAD_LEVEL_COUNT] = { "
        + ", ".join(f"{value}u" for value in load_counts)
        + " };",
        emit_u16_array("g_pal3_map_textures", map_textures),
        f"const u32 g_pal3_map_texture_count = {len(map_texture_names)}u;",
        "\n".join(frame_lines),
        f"const u32 g_pal3_role_frame_count = {len(role_frames)}u;",
        f"const u32 g_pal3_role_vertex_count = {len(role_frames[0])}u;",
        "\n".join(role_triangle_lines),
        f"const u32 g_pal3_role_triangle_count = {len(role_triangles)}u;",
        emit_u16_array("g_pal3_role_texture", role_texture),
        f"const u16 g_pal3_focal_length = {round(FOCAL_LENGTH)}u;",
        f"const s16 g_pal3_screen_center_y = {round(SCREEN_CENTER_Y)};",
        'const char g_pal3_asset_name[] = '
        '"scene/M01.cpk:1/1.POL + basedata.cpk:ROLE/101/J01.MV3";',
        f'const char g_pal3_asset_sha256[] = "{digest.hexdigest()}";',
        "",
    ]
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("\n\n".join(sections), encoding="ascii", newline="\n")


def main() -> None:
    args = parse_args()
    install = locate_install(args.install)
    lzo_path = locate_lzo(args.lzo)
    decoder = LzoDecoder(lzo_path)
    scene_path = install / "scene" / "M01.cpk"
    base_path = install / "basedata" / "basedata.cpk"
    if not scene_path.is_file() or not base_path.is_file():
        raise SystemExit(
            "The Simplified Chinese PAL3 resource depot is incomplete: "
            f"{scene_path} / {base_path}"
        )
    scene = CpkArchive(scene_path, decoder)
    base_data = CpkArchive(base_path, decoder)
    digest = hashlib.sha256()
    map_triangles, map_textures, texture_names = build_map(scene, digest)
    role_frames, role_triangles, role_texture = build_role(
        base_data, digest
    )
    emit_assets(
        args.output,
        map_triangles,
        map_textures,
        texture_names,
        role_frames,
        role_triangles,
        role_texture,
        digest,
    )
    print(f"PAL3 install: {install}")
    print(f"LZO library: {lzo_path}")
    print(
        f"Real map: M01/1, {len(map_triangles)} visible triangles, "
        f"{len(texture_names)} textures"
    )
    print(
        f"Real actor: ROLE/101/J01, {len(role_frames)} frames, "
        f"{len(role_frames[0])} vertices, {len(role_triangles)} triangles"
    )
    print(f"Generated (untracked): {args.output}")


if __name__ == "__main__":
    main()
