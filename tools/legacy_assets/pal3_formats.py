"""Validated PAL3 resource readers used by PAL3 for 9588.

They do not contain or download game assets.
"""

from __future__ import annotations

import ctypes
import math
import struct
from dataclasses import dataclass
from pathlib import Path


CPK_HEADER = struct.Struct("<32I")
CPK_ENTRY = struct.Struct("<7I")
CPK_IS_FILE = 0x1
CPK_IS_DELETED = 0x10


@dataclass(frozen=True)
class CpkEntry:
    crc: int
    flags: int
    parent_crc: int
    start: int
    packed_size: int
    original_size: int
    info_size: int
    name: str


class LzoDecoder:
    def __init__(self, library: Path) -> None:
        self.library = library.resolve()
        self.dll = ctypes.CDLL(str(self.library))
        if hasattr(self.dll, "lzo1x_decompress"):
            self.direct = True
            self.function = self.dll.lzo1x_decompress
            self.function.argtypes = (
                ctypes.c_void_p,
                ctypes.c_size_t,
                ctypes.c_void_p,
                ctypes.POINTER(ctypes.c_size_t),
                ctypes.c_void_p,
            )
        elif hasattr(self.dll, "pal_lzo_decompress"):
            self.direct = False
            self.function = self.dll.pal_lzo_decompress
            self.function.argtypes = (
                ctypes.c_void_p,
                ctypes.c_ulong,
                ctypes.c_void_p,
                ctypes.POINTER(ctypes.c_ulong),
            )
        else:
            raise ValueError(f"No supported LZO entry point in {self.library}")
        self.function.restype = ctypes.c_int

    def decompress(self, source: bytes, expected_size: int) -> bytes:
        source_buffer = ctypes.create_string_buffer(source)
        output_buffer = ctypes.create_string_buffer(expected_size)
        if self.direct:
            output_size = ctypes.c_size_t(expected_size)
            result = self.function(
                source_buffer,
                len(source),
                output_buffer,
                ctypes.byref(output_size),
                None,
            )
        else:
            output_size = ctypes.c_ulong(expected_size)
            result = self.function(
                source_buffer,
                len(source),
                output_buffer,
                ctypes.byref(output_size),
            )
        if result != 0:
            raise ValueError(f"LZO decompression failed with code {result}")
        if output_size.value != expected_size:
            raise ValueError(
                f"LZO size mismatch: {output_size.value} != {expected_size}"
            )
        return output_buffer.raw[: output_size.value]


class CpkArchive:
    def __init__(self, path: Path, lzo: LzoDecoder) -> None:
        self.path = path
        self.lzo = lzo
        with path.open("rb") as stream:
            raw_header = stream.read(CPK_HEADER.size)
            if len(raw_header) != CPK_HEADER.size:
                raise ValueError(f"Truncated CPK header: {path}")
            header = CPK_HEADER.unpack(raw_header)
            if header[0] != 0x1A545352 or header[1] != 1:
                raise ValueError(f"Not a PAL3 RST/CPK v1 archive: {path}")
            raw_entries = []
            for _ in range(header[5]):
                values = CPK_ENTRY.unpack(stream.read(CPK_ENTRY.size))
                raw_entries.append(values)

            entries = []
            for values in raw_entries:
                stream.seek(values[3] + values[4])
                raw_name = stream.read(values[6]).split(b"\0", 1)[0]
                name = raw_name.decode("gbk", errors="replace")
                entries.append(CpkEntry(*values, name))

        by_crc = {entry.crc: entry for entry in entries}
        cache: dict[int, str] = {0: ""}

        def full_path(entry: CpkEntry) -> str:
            cached = cache.get(entry.crc)
            if cached is not None:
                return cached
            parent = by_crc.get(entry.parent_crc)
            parent_path = full_path(parent) if parent else ""
            result = f"{parent_path}/{entry.name}".strip("/")
            cache[entry.crc] = result
            return result

        self.entries = {
            full_path(entry).replace("\\", "/").lower(): entry
            for entry in entries
            if not entry.flags & CPK_IS_DELETED
        }

    def read(self, name: str) -> bytes:
        key = name.replace("\\", "/").strip("/").lower()
        entry = self.entries.get(key)
        if entry is None:
            raise FileNotFoundError(f"{name} in {self.path}")
        if not entry.flags & CPK_IS_FILE:
            raise IsADirectoryError(name)
        with self.path.open("rb") as stream:
            stream.seek(entry.start)
            packed = stream.read(entry.packed_size)
        method = entry.flags >> 16
        if method == 1:
            return packed
        if method == 2:
            return self.lzo.decompress(packed, entry.original_size)
        raise ValueError(f"Unsupported CPK compression {method}: {name}")


class Reader:
    def __init__(self, data: bytes) -> None:
        self.data = data
        self.position = 0

    def read(self, size: int) -> bytes:
        result = self.data[self.position : self.position + size]
        if len(result) != size:
            raise EOFError(
                f"offset {self.position}, wanted {size}, got {len(result)}"
            )
        self.position += size
        return result

    def unpack(self, fmt: str):
        result = struct.unpack_from("<" + fmt, self.data, self.position)
        self.position += struct.calcsize("<" + fmt)
        return result

    def u32(self) -> int:
        return self.unpack("I")[0]

    def u8(self) -> int:
        return self.unpack("B")[0]

    def u16(self) -> int:
        return self.unpack("H")[0]

    def i32(self) -> int:
        return self.unpack("i")[0]

    def f32(self) -> float:
        return self.unpack("f")[0]

    def fixed_string(self, size: int) -> str:
        return self.read(size).split(b"\0", 1)[0].decode(
            "gbk", errors="replace"
        )

    def sized_string(self) -> str:
        size = self.u32()
        return self.read(size).rstrip(b"\0").decode("gbk", errors="replace")


@dataclass
class PolMaterial:
    use_alpha: bool
    texture_names: list[str]
    triangles: list[tuple[int, int, int]]


@dataclass
class PolMesh:
    vertices: list[tuple[float, float, float, float, float]]
    materials: list[PolMaterial]


@dataclass(frozen=True)
class CvdMaterial:
    texture_name: str
    triangles: tuple[tuple[int, int, int], ...]
    flags: int


@dataclass(frozen=True)
class CvdVectorKey:
    time: float
    value: tuple[float, float, float]


@dataclass(frozen=True)
class CvdRotationKey:
    time: float
    value: tuple[float, float, float, float]


@dataclass(frozen=True)
class CvdScaleKey:
    time: float
    scale: tuple[float, float, float]
    orientation: tuple[float, float, float, float]


@dataclass(frozen=True)
class CvdMesh:
    frames: tuple[
        tuple[tuple[float, float, float, float, float], ...], ...
    ]
    frame_times: tuple[float, ...]
    materials: tuple[CvdMaterial, ...]


@dataclass(frozen=True)
class CvdNode:
    scale_factor: float
    position: tuple[float, float, float]
    rotation: tuple[float, float, float, float]
    scale: tuple[float, float, float]
    scale_orientation: tuple[float, float, float, float]
    position_keys: tuple[CvdVectorKey, ...]
    rotation_keys: tuple[CvdRotationKey, ...]
    scale_keys: tuple[CvdScaleKey, ...]
    mesh: CvdMesh | None
    children: tuple["CvdNode", ...]


@dataclass(frozen=True)
class CvdFile:
    magic: bytes
    models: tuple[CvdNode, ...]
    duration: float


@dataclass(frozen=True)
class LgtLight:
    position: tuple[float, float, float]
    color: tuple[float, float, float]
    light_type: int
    enabled: int


@dataclass(frozen=True)
class LgtFile:
    lights: tuple[LgtLight, ...]


@dataclass(frozen=True)
class SceProcedureHeader:
    proc_id: int
    offset: int
    name: str


@dataclass(frozen=True)
class SceLocalVariable:
    kind: int
    payload: bytes


@dataclass(frozen=True)
class SceProcedure:
    proc_id: int
    name: str
    source_offset: int
    local_variables: tuple[SceLocalVariable, ...]
    code: bytes


@dataclass(frozen=True)
class SceFile:
    version: int
    headers: tuple[SceProcedureHeader, ...]
    procedures: tuple[SceProcedure, ...]
    compact: bool = False


@dataclass(frozen=True)
class NavCell:
    height: float
    distance_to_border: int


@dataclass(frozen=True)
class NavLayer:
    min_coord: tuple[float, float, float]
    max_coord: tuple[float, float, float]
    width: int
    height: int
    cells: tuple[NavCell, ...]


@dataclass(frozen=True)
class NavFile:
    version: int
    layers: tuple[NavLayer, ...]


@dataclass(frozen=True)
class ScnRole:
    index: int
    flags: int
    name: str
    facing_degrees: float
    nav_layer: int
    position_x: float
    position_z: float
    flag_0x54: int
    sce_proc_id: int
    action_name: str
    path_mode: int
    move_speed: int
    patrol_path: tuple[tuple[float, float, float], ...]
    monster_ids: tuple[int, int, int] = (0, 0, 0)
    monster_count: int = 0
    monster_can_respawn: int = 0
    persistent_slot: int = 0
    fixed_height: float | None = None
    hold_animated: int = 0


@dataclass(frozen=True)
class ScnNode:
    index: int
    init_active: int
    times: int
    switch_state: int
    name: str
    position: tuple[float, float, float]
    rotation_degrees: float
    nav_trigger_min: tuple[int, int]
    nav_trigger_max: tuple[int, int]
    node_type: int
    nav_layer: int
    trigger_type: int
    is_non_blocking: int
    save_state: int
    element_type: int
    parameters: tuple[int, ...]
    ladder_nav_coord1: tuple[int, int]
    ladder_nav_coord2: tuple[int, int]
    ladder_switch_layer: int
    sce_proc_id: int
    linked_object_id: int
    path: tuple[tuple[float, float, float], ...]
    aabb_min: tuple[float, float, float]
    aabb_max: tuple[float, float, float]
    sfx_name: str
    persistent_slot: int = 0
    effect_model_type: int = 0


@dataclass(frozen=True)
class ScnFile:
    cpk_name: str
    scene_name: str
    scene_base_name: str
    global_scene_index: int
    is_night: bool
    skybox_id: int
    roles: tuple[ScnRole, ...]
    nodes: tuple[ScnNode, ...]


SCN_HEADER_SIZE = 150
SCN_ROLE_SIZE = 456
SCN_NODE_SIZE = 620


def _cvd_basis_position(
    position: tuple[float, float, float]
) -> tuple[float, float, float]:
    return (position[0], position[2], -position[1])


def _cvd_basis_quaternion(
    quaternion: tuple[float, float, float, float],
    inverse: bool,
) -> tuple[float, float, float, float]:
    x, y, z, w = quaternion
    result = (x, z, -y, w)
    length = math.sqrt(sum(component * component for component in result))
    if not math.isfinite(length) or length < 1.0e-8:
        return (0.0, 0.0, 0.0, 1.0)
    result = tuple(component / length for component in result)
    if inverse:
        return (-result[0], -result[1], -result[2], result[3])
    return result


def _cvd_axis_angle(
    axis: tuple[float, float, float], angle: float
) -> tuple[float, float, float, float]:
    length = math.sqrt(sum(component * component for component in axis))
    if not math.isfinite(length) or length < 1.0e-8:
        return (0.0, 0.0, 0.0, 1.0)
    sine = math.sin(angle * 0.5) / length
    return (
        axis[0] * sine,
        axis[1] * sine,
        axis[2] * sine,
        math.cos(angle * 0.5),
    )


def _read_cvd_position_keys(
    reader: Reader,
) -> tuple[CvdVectorKey, ...]:
    count = reader.i32()
    if count < 0 or count > 4096:
        raise ValueError("CVD position key count is unreasonable")
    version = reader.u8()
    keys = []
    for _ in range(count):
        values = reader.unpack("11f")
        time = values[0]
        unknown = values[1:]
        if version == 1:
            source = unknown[6:9]
        elif version == 2:
            source = unknown[7:10]
        elif version == 3:
            source = unknown[1:4]
        else:
            raise ValueError(
                f"Unsupported CVD position key version {version}"
            )
        value = _cvd_basis_position(source)
        if not all(math.isfinite(component) for component in (time, *value)):
            raise ValueError("CVD position key is not finite")
        if keys and time < keys[-1].time:
            raise ValueError("CVD position keys are not ordered")
        keys.append(CvdVectorKey(time=time, value=value))
    return tuple(keys) or (
        CvdVectorKey(time=0.0, value=(0.0, 0.0, 0.0)),
    )


def _read_cvd_rotation_keys(
    reader: Reader,
) -> tuple[CvdRotationKey, ...]:
    count = reader.i32()
    if count < 0 or count > 4096:
        raise ValueError("CVD rotation key count is unreasonable")
    version = reader.u8()
    keys = []
    for _ in range(count):
        values = reader.unpack("11f")
        time = values[0]
        unknown = values[1:]
        if version == 1:
            source = _cvd_axis_angle(
                unknown[6:9], unknown[9]
            )
        elif version in (2, 3):
            source = tuple(unknown[1:5])
        else:
            raise ValueError(
                f"Unsupported CVD rotation key version {version}"
            )
        value = _cvd_basis_quaternion(source, inverse=True)
        if not all(math.isfinite(component) for component in (time, *value)):
            raise ValueError("CVD rotation key is not finite")
        if keys and time < keys[-1].time:
            raise ValueError("CVD rotation keys are not ordered")
        keys.append(CvdRotationKey(time=time, value=value))
    return tuple(keys) or (
        CvdRotationKey(
            time=0.0, value=(0.0, 0.0, 0.0, 1.0)
        ),
    )


def _read_cvd_scale_keys(
    reader: Reader,
) -> tuple[CvdScaleKey, ...]:
    count = reader.i32()
    if count < 0 or count > 4096:
        raise ValueError("CVD scale key count is unreasonable")
    version = reader.u8()
    keys = []
    for _ in range(count):
        values = reader.unpack("15f")
        time = values[0]
        unknown = values[1:]
        if version == 1:
            quaternion = tuple(unknown[9:13])
            source_scale = unknown[6:9]
        elif version == 2:
            quaternion = tuple(unknown[10:14])
            source_scale = unknown[7:10]
        elif version == 3:
            quaternion = tuple(unknown[4:8])
            source_scale = unknown[1:4]
        else:
            raise ValueError(
                f"Unsupported CVD scale key version {version}"
            )
        orientation = _cvd_basis_quaternion(
            quaternion, inverse=False
        )
        scale = (
            source_scale[0],
            source_scale[2],
            source_scale[1],
        )
        if not all(
            math.isfinite(component)
            for component in (time, *scale, *orientation)
        ):
            raise ValueError("CVD scale key is not finite")
        if keys and time < keys[-1].time:
            raise ValueError("CVD scale keys are not ordered")
        keys.append(
            CvdScaleKey(
                time=time,
                scale=scale,
                orientation=orientation,
            )
        )
    return tuple(keys) or (
        CvdScaleKey(
            time=0.0,
            scale=(1.0, 1.0, 1.0),
            orientation=(0.0, 0.0, 0.0, 1.0),
        ),
    )


def read_cvd(data: bytes) -> CvdFile:
    reader = Reader(data)
    magic = reader.read(4)
    if magic not in (b"cvdf", b"cvds"):
        raise ValueError("Not a CVD file")
    model_count = reader.u32()
    if model_count > 4096:
        raise ValueError("CVD model count is unreasonable")
    extended_material = magic == b"cvds"
    total_nodes = 0

    def read_node(depth: int) -> CvdNode:
        nonlocal total_nodes
        if depth > 64:
            raise ValueError("CVD node hierarchy is too deep")
        total_nodes += 1
        if total_nodes > 8192:
            raise ValueError("CVD node count is unreasonable")
        has_model = reader.u8()
        scale_factor = 1.0
        position = (0.0, 0.0, 0.0)
        rotation = (0.0, 0.0, 0.0, 1.0)
        scale = (1.0, 1.0, 1.0)
        scale_orientation = (0.0, 0.0, 0.0, 1.0)
        position_keys = (
            CvdVectorKey(0.0, position),
        )
        rotation_keys = (
            CvdRotationKey(0.0, rotation),
        )
        scale_keys = (
            CvdScaleKey(0.0, scale, scale_orientation),
        )
        mesh = None
        if has_model:
            position_keys = _read_cvd_position_keys(reader)
            rotation_keys = _read_cvd_rotation_keys(reader)
            scale_keys = _read_cvd_scale_keys(reader)
            position = position_keys[0].value
            rotation = rotation_keys[0].value
            scale = scale_keys[0].scale
            scale_orientation = scale_keys[0].orientation
            scale_factor = reader.f32()
            frame_count = reader.u32()
            vertex_count = reader.u32()
            if (
                frame_count > 1024
                or vertex_count > 1_000_000
                or frame_count * vertex_count > 4_000_000
            ):
                raise ValueError("CVD mesh dimensions are unreasonable")
            frames = []
            for _ in range(frame_count):
                vertices = []
                for _ in range(vertex_count):
                    tx, ty, _nx, _ny, _nz, px, py, pz = (
                        reader.unpack("8f")
                    )
                    if not all(
                        math.isfinite(value) for value in (px, py, pz)
                    ):
                        raise ValueError("CVD vertex position is not finite")
                    # PAL3's M17/9 _j.cvd uses NaN UVs on two valid,
                    # textured bottom faces.  The Windows renderer treats
                    # those missing coordinates as zero; normalize only the
                    # UV channel while keeping geometry validation strict.
                    if not math.isfinite(tx):
                        tx = 0.0
                    if not math.isfinite(ty):
                        ty = 0.0
                    vertex = (px, pz, -py, tx, ty)
                    vertices.append(vertex)
                frames.append(tuple(vertices))
            raw_frame_times = tuple(
                reader.unpack(f"{frame_count}f")
            ) if frame_count else ()
            if raw_frame_times:
                first_frame_time = raw_frame_times[0]
                frame_times = tuple(
                    value - first_frame_time
                    for value in raw_frame_times
                )
                if (
                    not all(math.isfinite(value) for value in frame_times)
                    or any(
                        frame_times[index] < frame_times[index - 1]
                        for index in range(1, len(frame_times))
                    )
                ):
                    raise ValueError(
                        "CVD mesh frame times are invalid"
                    )
            else:
                frame_times = ()
            material_count = reader.u32()
            if material_count > 4096:
                raise ValueError(
                    "CVD material count is unreasonable"
                )
            materials = []
            for _ in range(material_count):
                flags = reader.u8()
                reader.read(4 * 4 + 4)
                texture_name = reader.fixed_string(64)
                triangle_count = reader.u32()
                if triangle_count > 1_000_000:
                    raise ValueError(
                        "CVD triangle count is unreasonable"
                    )
                triangles = []
                for _ in range(triangle_count):
                    triangle = reader.unpack("3H")
                    if any(index >= vertex_count for index in triangle):
                        raise ValueError(
                            "CVD triangle index is out of range"
                        )
                    triangles.append(triangle)
                if extended_material:
                    extra_count = reader.u32()
                    if extra_count > 1_000_000:
                        raise ValueError(
                            "CVD material extra count is unreasonable"
                        )
                    reader.read(extra_count * 24)
                materials.append(
                    CvdMaterial(
                        texture_name=texture_name,
                        triangles=tuple(triangles),
                        flags=flags,
                    )
                )
            reader.read(16 * 4)
            mesh = CvdMesh(
                frames=tuple(frames),
                frame_times=frame_times,
                materials=tuple(materials),
            )
        child_count = reader.u32()
        if child_count > 4096:
            raise ValueError("CVD child count is unreasonable")
        children = tuple(
            read_node(depth + 1) for _ in range(child_count)
        )
        return CvdNode(
            scale_factor=scale_factor,
            position=position,
            rotation=rotation,
            scale=scale,
            scale_orientation=scale_orientation,
            position_keys=position_keys,
            rotation_keys=rotation_keys,
            scale_keys=scale_keys,
            mesh=mesh,
            children=children,
        )

    models = tuple(read_node(0) for _ in range(model_count))
    if reader.position != len(data):
        raise ValueError(
            f"CVD trailing data: {len(data) - reader.position} bytes"
        )
    def node_duration(node: CvdNode) -> float:
        duration = max(
            node.position_keys[-1].time,
            node.rotation_keys[-1].time,
            node.scale_keys[-1].time,
            node.mesh.frame_times[-1]
            if node.mesh is not None and node.mesh.frame_times
            else 0.0,
        )
        for child in node.children:
            duration = max(duration, node_duration(child))
        return duration

    return CvdFile(
        magic=magic,
        models=models,
        duration=max(
            (node_duration(node) for node in models),
            default=0.0,
        ),
    )


def read_lgt(data: bytes) -> LgtFile:
    reader = Reader(data)
    light_count = reader.u32()
    if light_count > 4096:
        raise ValueError("LGT light count is unreasonable")
    if len(data) != 4 + light_count * 148:
        raise ValueError("LGT file size does not match light count")
    lights = []
    for _ in range(light_count):
        transform = reader.unpack("16f")
        reader.f32()
        color = reader.unpack("3f")
        reader.read(5 * 4)
        light_type = reader.u32()
        enabled = reader.u32()
        reader.read(2 * 4)
        reader.unpack("2f")
        reader.f32()
        reader.unpack("5f")
        position = tuple(transform[12:15])
        if not all(
            math.isfinite(value) for value in (*position, *color)
        ):
            raise ValueError("LGT contains a non-finite light")
        lights.append(
            LgtLight(
                position=position,
                color=tuple(color),
                light_type=light_type,
                enabled=enabled,
            )
        )
    return LgtFile(lights=tuple(lights))


def read_sce(data: bytes) -> SceFile:
    """Read one PAL3 SCE module without interpreting its bytecode."""

    reader = Reader(data)
    if reader.read(4) != b"SCE\0":
        raise ValueError("Not a PAL3 SCE file")
    version = reader.u8()
    if version != 1:
        raise ValueError(f"Unsupported SCE version: {version}")
    procedure_count = reader.u16()
    if procedure_count > 0x4000:
        raise ValueError(f"Implausible SCE procedure count: {procedure_count}")

    headers: list[SceProcedureHeader] = []
    seen_ids: set[int] = set()
    compact_headers = False
    if procedure_count:
        compact_header_end = 7 + procedure_count * 8
        if len(data) >= 15:
            compact_headers = (
                struct.unpack_from("<I", data, 11)[0]
                == compact_header_end
            )
    for _ in range(procedure_count):
        proc_id = reader.u32()
        offset = reader.u32()
        # Main scene modules duplicate a fixed-size procedure name in each
        # header.  The licensed pawnshop subgame uses the older compact
        # header and keeps the name only in the procedure body.
        name = "" if compact_headers else reader.fixed_string(64)
        if proc_id in seen_ids:
            raise ValueError(f"Duplicate SCE procedure id: {proc_id}")
        seen_ids.add(proc_id)
        headers.append(SceProcedureHeader(proc_id, offset, name))

    header_end = reader.position
    previous_offset = header_end
    for header in headers:
        if header.offset < header_end or header.offset < previous_offset:
            raise ValueError(
                f"Invalid SCE procedure offset {header.offset} "
                f"for id {header.proc_id}"
            )
        if header.offset >= len(data):
            raise ValueError(
                f"SCE procedure offset outside file: {header.offset}"
            )
        previous_offset = header.offset

    procedures: list[SceProcedure] = []
    for index, header in enumerate(headers):
        procedure_end = (
            headers[index + 1].offset
            if index + 1 < len(headers)
            else len(data)
        )
        reader.position = header.offset
        proc_id = reader.u32()
        if proc_id != header.proc_id:
            raise ValueError(
                f"SCE procedure id mismatch at {header.offset}: "
                f"{proc_id} != {header.proc_id}"
            )
        name_size = reader.u16()
        if name_size == 0 or reader.position + name_size > procedure_end:
            raise ValueError(
                f"Invalid SCE procedure name size for id {proc_id}"
            )
        raw_name = reader.read(name_size)
        if raw_name[-1] != 0:
            raise ValueError(
                f"SCE procedure name is not terminated for id {proc_id}"
            )
        name = raw_name[:-1].decode("gbk")
        if header.name and name != header.name:
            raise ValueError(
                f"SCE procedure name mismatch for id {proc_id}: "
                f"{name!r} != {header.name!r}"
            )
        if not header.name:
            headers[index] = SceProcedureHeader(
                header.proc_id, header.offset, name
            )

        local_count = reader.u16()
        if local_count > 0x4000:
            raise ValueError(
                f"Implausible SCE local count for id {proc_id}: "
                f"{local_count}"
            )
        local_variables: list[SceLocalVariable] = []
        for _ in range(local_count):
            kind = reader.u8()
            payload_size = reader.u16()
            if reader.position + payload_size > procedure_end:
                raise ValueError(
                    f"SCE local payload crosses procedure {proc_id}"
                )
            local_variables.append(
                SceLocalVariable(kind, reader.read(payload_size))
            )

        code_size = reader.u32()
        if reader.position + code_size != procedure_end:
            raise ValueError(
                f"SCE procedure {proc_id} size mismatch: "
                f"code ends at {reader.position + code_size}, "
                f"expected {procedure_end}"
            )
        procedures.append(
            SceProcedure(
                proc_id,
                name,
                header.offset,
                tuple(local_variables),
                reader.read(code_size),
            )
        )

    if procedure_count == 0 and header_end != len(data):
        raise ValueError("Trailing data in empty SCE file")
    return SceFile(
        version,
        tuple(headers),
        tuple(procedures),
        compact_headers,
    )


def read_scn(data: bytes) -> ScnFile:
    reader = Reader(data)
    if reader.read(4) != b"SCN\0":
        raise ValueError("Not an SCN file")
    if reader.u16() != 1:
        raise ValueError("Unsupported SCN version")
    role_count = reader.u16()
    role_offset = reader.u32()
    node_count = reader.u16()
    node_offset = reader.u32()
    cpk_name = reader.fixed_string(32)
    scene_name = reader.fixed_string(32)
    scene_base_name = reader.fixed_string(32)
    global_scene_index = reader.u32()
    is_night = reader.u32()
    skybox_id = reader.u32()
    if role_count > 1024 or node_count > 4096:
        raise ValueError("SCN object count is unreasonable")
    role_end = role_offset + role_count * SCN_ROLE_SIZE
    node_end = node_offset + node_count * SCN_NODE_SIZE
    if (
        role_offset < SCN_HEADER_SIZE
        or role_end != node_offset
        or node_end != len(data)
    ):
        raise ValueError("SCN record ranges are inconsistent")

    roles = []
    for role_index in range(role_count):
        start = role_offset + role_index * SCN_ROLE_SIZE
        record = Reader(data[start : start + SCN_ROLE_SIZE])
        index = record.u8()
        flags = record.u8()
        name = record.fixed_string(64)
        record.read(2)
        facing = record.f32()
        nav_layer = record.u32()
        position_x = record.f32()
        position_z = record.f32()
        flag_0x54 = record.u32()
        init_behavior = record.u32()
        sce_proc_id = record.u32()
        fixed_height = record.f32()
        action_name = record.fixed_string(16)
        monster_ids = record.unpack("3I")
        monster_count = record.u8()
        monster_can_respawn = record.u8()
        record.read(2)
        path_mode = init_behavior
        waypoint_count = record.u32()
        if waypoint_count > 16:
            raise ValueError(
                f"SCN role {role_index} has too many waypoints"
            )
        path_values = record.unpack("48I")
        patrol_path = []
        for waypoint_index in range(waypoint_count):
            base = waypoint_index * 3
            patrol_path.append(
                tuple(
                    struct.unpack("<f", struct.pack("<I", path_values[
                        base + component
                    ]))[0]
                    for component in range(3)
                )
            )
        record.read(4)
        hold_animated = record.u32()
        move_speed = record.u32()
        record.read(29 * 4)
        if record.position != SCN_ROLE_SIZE:
            raise ValueError("SCN role record size mismatch")
        roles.append(
            ScnRole(
                index=index,
                flags=flags,
                name=name,
                facing_degrees=facing,
                nav_layer=nav_layer,
                position_x=position_x,
                position_z=position_z,
                flag_0x54=flag_0x54,
                sce_proc_id=sce_proc_id,
                action_name=action_name,
                path_mode=path_mode,
                move_speed=move_speed,
                patrol_path=tuple(patrol_path),
                monster_ids=monster_ids,
                monster_count=monster_count,
                monster_can_respawn=monster_can_respawn,
                fixed_height=fixed_height,
                hold_animated=hold_animated,
            )
        )

    nodes = []
    for node_index in range(node_count):
        start = node_offset + node_index * SCN_NODE_SIZE
        record = Reader(data[start : start + SCN_NODE_SIZE])
        index = record.u8()
        init_active = record.u8()
        times = record.u8()
        switch_state = record.u8()
        name = record.fixed_string(32)
        trigger_type = record.u8()
        is_non_blocking = record.u8()
        record.read(2)
        position = record.unpack("3f")
        rotation = record.f32()
        nav_trigger_min = (record.i32(), record.i32())
        nav_trigger_max = (record.i32(), record.i32())
        node_type = record.u8()
        save_state = record.u8()
        nav_layer = record.u8()
        element_type = record.u8()
        parameters = record.unpack("6i")
        ladder_coord1 = (parameters[0], parameters[1])
        ladder_coord2 = (parameters[2], parameters[3])
        ladder_switch_layer = parameters[4]
        record.read(1 + 2 + 1 + 2 + 2 + 2 + 1 + 16 + 1)
        sce_proc_id = record.u32()
        path_count = record.i32()
        if path_count < 0 or path_count > 16:
            raise ValueError(
                f"SCN node {node_index} has too many waypoints"
            )
        path_values = record.unpack("48I")
        path = []
        for waypoint_index in range(path_count):
            base = waypoint_index * 3
            path.append(
                tuple(
                    struct.unpack(
                        "<f",
                        struct.pack(
                            "<I", path_values[base + component]
                        ),
                    )[0]
                    for component in range(3)
                )
            )
        linked_object_id = record.u16()
        record.read(32 + 1 + 1)
        aabb_min = record.unpack("3f")
        aabb_max = record.unpack("3f")
        record.read(4)
        sfx_name = record.fixed_string(8)
        effect_model_type = record.u32()
        record.read(2 * 4 + 208)
        if record.position != SCN_NODE_SIZE:
            raise ValueError("SCN node record size mismatch")
        nodes.append(
            ScnNode(
                index=index,
                init_active=init_active,
                times=times,
                switch_state=switch_state,
                name=name,
                position=position,
                rotation_degrees=rotation,
                nav_trigger_min=nav_trigger_min,
                nav_trigger_max=nav_trigger_max,
                node_type=node_type,
                nav_layer=nav_layer,
                trigger_type=trigger_type,
                is_non_blocking=is_non_blocking,
                save_state=save_state,
                element_type=element_type,
                parameters=parameters,
                ladder_nav_coord1=ladder_coord1,
                ladder_nav_coord2=ladder_coord2,
                ladder_switch_layer=ladder_switch_layer,
                sce_proc_id=sce_proc_id,
                linked_object_id=linked_object_id,
                path=tuple(path),
                aabb_min=aabb_min,
                aabb_max=aabb_max,
                sfx_name=sfx_name,
                effect_model_type=effect_model_type,
            )
        )

    return ScnFile(
        cpk_name=cpk_name,
        scene_name=scene_name,
        scene_base_name=scene_base_name,
        global_scene_index=global_scene_index,
        is_night=is_night == 1,
        skybox_id=skybox_id,
        roles=tuple(roles),
        nodes=tuple(nodes),
    )


def read_nav(data: bytes) -> NavFile:
    reader = Reader(data)
    if reader.read(4) != b"NAV\0":
        raise ValueError("Not a NAV file")
    version, layer_count = reader.unpack("BB")
    if version not in (1, 2):
        raise ValueError(f"Unsupported NAV version {version}")
    if not 0 < layer_count <= 8:
        raise ValueError(f"Invalid NAV layer count {layer_count}")
    maps_offset, unknown_offset = reader.unpack("II")
    if (
        maps_offset < 14
        or maps_offset >= len(data)
        or unknown_offset < maps_offset
        or unknown_offset > len(data)
    ):
        raise ValueError("NAV section offsets are out of bounds")
    reader.position = maps_offset
    layers = []
    for _ in range(layer_count):
        if version == 2:
            reader.read(8 * 16)
        max_coord = reader.unpack("3f")
        min_coord = reader.unpack("3f")
        width, height = reader.unpack("II")
        if width == 0 or height == 0 or width > 4096 or height > 4096:
            raise ValueError(f"Invalid NAV grid size {width}x{height}")
        if width > 0xFFFFFFFF // height:
            raise ValueError("NAV grid cell count overflows")
        cells = tuple(
            NavCell(*reader.unpack("fI"))
            for _ in range(width * height)
        )
        layers.append(
            NavLayer(
                min_coord=min_coord,
                max_coord=max_coord,
                width=width,
                height=height,
                cells=cells,
            )
        )
    if reader.position > unknown_offset:
        raise ValueError("NAV map data overlaps its trailing section")
    return NavFile(version=version, layers=tuple(layers))


def read_pol(data: bytes) -> list[PolMesh]:
    reader = Reader(data)
    if reader.read(4) != b"POLY":
        raise ValueError("Not a POLY file")
    flag, mesh_count = reader.unpack("II")
    reader.read(mesh_count * 52)
    if flag > 100:
        unknown_count = reader.u32()
        for _ in range(unknown_count):
            reader.read(32 + 64 + 4)
            reader.read(reader.u32())

    meshes = []
    for _ in range(mesh_count):
        reader.read(24)
        vertex_type, vertex_count = reader.unpack("II")
        vertices = []
        for _ in range(vertex_count):
            x, y, z = reader.unpack("3f")
            if vertex_type & 0x2:
                reader.read(12)
            if vertex_type & 0x4:
                reader.read(4)
            if vertex_type & 0x8:
                reader.read(4)
            u, v = reader.unpack("2f")
            if vertex_type & 0x20:
                u, v = reader.unpack("2f")
            if vertex_type & 0x40:
                reader.read(8)
            if vertex_type & 0x80:
                reader.read(8)
            if vertex_type & 0x100:
                reader.read(16)
            vertices.append((x, y, z, u, v))

        materials = []
        for _ in range(reader.u32()):
            use_alpha = reader.u32() != 0
            reader.read(16 * 4 + 4)
            texture_names = [
                reader.read(64)
                .split(b"\0", 1)[0]
                .decode("gbk", errors="replace")
                for _ in range(reader.u32())
            ]
            reader.read(12)
            triangles = [
                reader.unpack("3H") for _ in range(reader.u32())
            ]
            materials.append(
                PolMaterial(use_alpha, texture_names, triangles)
            )
        meshes.append(PolMesh(vertices, materials))

    if reader.position != len(data):
        raise ValueError(f"POL parser left {len(data) - reader.position} bytes")
    return meshes


@dataclass
class Mv3Model:
    frames: list[list[tuple[int, int, int]]]
    texcoords: list[tuple[float, float]]
    triangles: list[
        tuple[
            tuple[int, int, int],
            tuple[int, int, int],
            int,
        ]
    ]


@dataclass
class Mv3File:
    duration_gamebox_ticks: int
    texture_names: list[str]
    material_colors: list[tuple[float, float, float, float]]
    models: list[Mv3Model]


@dataclass(frozen=True)
class MshBone:
    node_type: int
    name: str
    translation: tuple[float, float, float]
    rotation: tuple[float, float, float, float]
    scale: tuple[float, ...]
    flip_scale_sign: float
    local_transform: tuple[float, ...]
    bone_id: int
    parent_id: int


@dataclass(frozen=True)
class MshVertex:
    position: tuple[float, float, float]
    influences: tuple[tuple[int, int], ...]


@dataclass(frozen=True)
class MshFace:
    indices: tuple[int, int, int]
    u: tuple[tuple[float, float], ...]
    v: tuple[tuple[float, float], ...]


@dataclass(frozen=True)
class MshMesh:
    material_id: int
    layer_flags: int
    vertices: tuple[MshVertex, ...]
    faces: tuple[MshFace, ...]


@dataclass(frozen=True)
class MshFile:
    bones: tuple[MshBone, ...]
    meshes: tuple[MshMesh, ...]


@dataclass(frozen=True)
class MovKeyFrame:
    seconds: float
    translation: tuple[float, float, float]
    rotation: tuple[float, float, float, float]
    scale: tuple[float, ...]


@dataclass(frozen=True)
class MovTrack:
    bone_id: int
    bone_name: str
    animation_flags: int
    key_frames: tuple[MovKeyFrame, ...]


@dataclass(frozen=True)
class MovFile:
    duration: float
    tracks: tuple[MovTrack, ...]
    events: tuple[tuple[float, str], ...]


def _validated_count(value: int, label: str, maximum: int) -> int:
    if value < 0 or value > maximum:
        raise ValueError(f"Invalid {label}: {value}")
    return value


def _validated_floats(values, label: str):
    result = tuple(values)
    if not all(math.isfinite(value) for value in result):
        raise ValueError(f"{label} contains a non-finite value")
    return result


def read_msh(data: bytes) -> MshFile:
    reader = Reader(data)
    if reader.read(4) != b"msh\0":
        raise ValueError("Not an MSH file")
    version, skeleton_offset, mesh_offset = reader.unpack("III")
    if version != 100:
        raise ValueError(f"Unsupported MSH version: {version}")
    if skeleton_offset != reader.position:
        raise ValueError(
            f"MSH skeleton offset mismatch: {skeleton_offset}"
        )
    if mesh_offset <= skeleton_offset or mesh_offset >= len(data):
        raise ValueError(f"MSH mesh offset is out of bounds: {mesh_offset}")

    bones: list[MshBone] = []
    bone_ids: set[int] = set()

    def read_bone(parent_id: int, depth: int) -> None:
        if depth > 256:
            raise ValueError("MSH bone hierarchy is too deep")
        node_type = reader.i32()
        name_length = _validated_count(
            reader.i32(), "MSH bone name length", 4096
        )
        name = reader.read(name_length).rstrip(b"\0").decode(
            "gbk", errors="replace"
        )
        translation = _validated_floats(
            reader.unpack("3f"), "MSH bone translation"
        )
        rotation = _validated_floats(
            reader.unpack("4f"), "MSH bone rotation"
        )
        scale = _validated_floats(
            reader.unpack("9f"), "MSH bone scale"
        )
        flip_scale_sign = reader.f32()
        if not math.isfinite(flip_scale_sign):
            raise ValueError("MSH bone flip scale is non-finite")
        local_transform = _validated_floats(
            reader.unpack("16f"), "MSH bone local transform"
        )
        bone_id, stored_parent_id, child_count = reader.unpack("iii")
        _validated_count(child_count, "MSH child bone count", 4096)
        if bone_id < 0 or bone_id > 255:
            raise ValueError(f"Invalid MSH bone id: {bone_id}")
        if bone_id in bone_ids:
            raise ValueError(f"Duplicate MSH bone id: {bone_id}")
        if (
            (depth == 0 and stored_parent_id not in (-1, 0))
            or (depth > 0 and stored_parent_id != parent_id)
        ):
            raise ValueError(
                "MSH bone parent mismatch: "
                f"{stored_parent_id} != {parent_id}"
            )
        bone_ids.add(bone_id)
        bones.append(
            MshBone(
                node_type,
                name,
                translation,
                rotation,
                scale,
                flip_scale_sign,
                local_transform,
                bone_id,
                stored_parent_id,
            )
        )
        for _ in range(child_count):
            read_bone(bone_id, depth + 1)

    root_child_count = _validated_count(
        reader.i32(), "MSH root child bone count", 4096
    )
    for _ in range(root_child_count):
        read_bone(0, 0)
    if reader.position != mesh_offset:
        raise ValueError(
            f"MSH mesh offset mismatch: {reader.position} != {mesh_offset}"
        )

    meshes = []
    mesh_count = _validated_count(
        reader.i32(), "MSH submesh count", 4096
    )
    for _ in range(mesh_count):
        (
            material_id,
            vertex_count,
            face_count,
            spring_count,
            lod_count,
            layer_flags,
        ) = reader.unpack("6i")
        _validated_count(vertex_count, "MSH vertex count", 0xFFFF)
        _validated_count(face_count, "MSH face count", 0x100000)
        _validated_count(spring_count, "MSH spring count", 0x100000)
        _validated_count(lod_count, "MSH LOD count", 0x100000)
        if material_id < 0 or material_id > 0xFFFF:
            raise ValueError(f"Invalid MSH material id: {material_id}")
        if not layer_flags & 0x1:
            raise ValueError("MSH submesh has no position layer")
        positions = tuple(
            _validated_floats(
                reader.unpack("3f"), "MSH vertex position"
            )
            for _ in range(vertex_count)
        )
        influences: list[tuple[tuple[int, int], ...]] = [
            () for _ in range(vertex_count)
        ]
        if layer_flags & 0x800:
            for vertex_index in range(vertex_count):
                influence_count = reader.u8()
                if influence_count > 32:
                    raise ValueError(
                        "MSH vertex has too many bone influences: "
                        f"{influence_count}"
                    )
                vertex_influences = tuple(
                    (reader.u8(), reader.u8())
                    for _ in range(influence_count)
                )
                if any(bone_id not in bone_ids for bone_id, _ in vertex_influences):
                    raise ValueError("MSH vertex references an unknown bone")
                influences[vertex_index] = vertex_influences
        vertices = tuple(
            MshVertex(position, influences[index])
            for index, position in enumerate(positions)
        )
        faces = []
        for _ in range(face_count):
            indices = reader.unpack("3i")
            if any(index < 0 or index >= vertex_count for index in indices):
                raise ValueError("MSH face vertex index is out of range")
            reader.unpack("4H")
            raw_u = reader.unpack("6f")
            raw_v = reader.unpack("6f")
            u = tuple(
                _validated_floats(raw_u[index : index + 2], "MSH face U")
                for index in range(0, 6, 2)
            )
            v = tuple(
                _validated_floats(raw_v[index : index + 2], "MSH face V")
                for index in range(0, 6, 2)
            )
            faces.append(MshFace(indices, u, v))
        meshes.append(
            MshMesh(
                material_id,
                layer_flags,
                vertices,
                tuple(faces),
            )
        )

    if reader.position != len(data):
        raise ValueError(f"MSH parser left {len(data) - reader.position} bytes")
    return MshFile(tuple(bones), tuple(meshes))


def read_mov(data: bytes) -> MovFile:
    reader = Reader(data)
    if reader.read(4) != b"anm\0":
        raise ValueError("Not a MOV file")
    version = reader.i32()
    if version != 100:
        raise ValueError(f"Unsupported MOV version: {version}")
    reader.f32()  # PAL3 stores an unreliable duration; keys are authoritative.
    track_count = _validated_count(
        reader.i32(), "MOV animation track count", 4096
    )
    vertex_count = _validated_count(
        reader.i32(), "MOV vertex animation count", 0x100000
    )
    event_count = _validated_count(
        reader.i32(), "MOV animation event count", 0x100000
    )
    if vertex_count:
        raise ValueError(
            "MOV vertex animation tracks are not supported: "
            f"{vertex_count}"
        )
    events = []
    for _ in range(event_count):
        seconds = reader.f32()
        if not math.isfinite(seconds) or seconds < 0.0:
            raise ValueError(f"Invalid MOV event time: {seconds}")
        events.append((seconds, reader.fixed_string(16)))

    tracks = []
    bone_ids: set[int] = set()
    duration = 0.0
    for _ in range(track_count):
        bone_id = reader.i32()
        name_length = _validated_count(
            reader.i32(), "MOV bone name length", 4096
        )
        bone_name = reader.read(name_length).rstrip(b"\0").decode(
            "gbk", errors="replace"
        )
        key_count = _validated_count(
            reader.i32(), "MOV key frame count", 0x100000
        )
        animation_flags = reader.i32()
        if bone_id < 0 or bone_id > 255:
            raise ValueError(f"Invalid MOV bone id: {bone_id}")
        if bone_id in bone_ids:
            raise ValueError(f"Duplicate MOV bone id: {bone_id}")
        bone_ids.add(bone_id)
        keys = []
        previous_seconds = -1.0
        for _ in range(key_count):
            seconds = reader.f32()
            if (
                not math.isfinite(seconds)
                or seconds < 0.0
                or seconds < previous_seconds
            ):
                raise ValueError(f"Invalid MOV key time: {seconds}")
            previous_seconds = seconds
            translation = _validated_floats(
                reader.unpack("3f"), "MOV key translation"
            )
            rotation = _validated_floats(
                reader.unpack("4f"), "MOV key rotation"
            )
            scale = _validated_floats(
                reader.unpack("9f"), "MOV key scale"
            )
            keys.append(
                MovKeyFrame(
                    seconds,
                    translation,
                    rotation,
                    scale,
                )
            )
            duration = max(duration, seconds)
        tracks.append(
            MovTrack(
                bone_id,
                bone_name,
                animation_flags,
                tuple(keys),
            )
        )
    if reader.position != len(data):
        raise ValueError(f"MOV parser left {len(data) - reader.position} bytes")
    return MovFile(duration, tuple(tracks), tuple(events))


def read_mv3(data: bytes) -> Mv3File:
    reader = Reader(data)
    if reader.read(4) != b"MV3\0":
        raise ValueError("Not an MV3 file")
    (
        _version,
        duration,
        texture_count,
        unknown_count,
        model_count,
        action_count,
    ) = reader.unpack("6I")
    reader.read(action_count * 20)
    for _ in range(unknown_count):
        reader.read(64 + 4)
        reader.read(reader.u32() * 17 * 4)

    texture_names = []
    material_colors = []
    for _ in range(texture_count):
        material_values = reader.unpack("17f")
        names = [reader.sized_string() for _ in range(4)]
        texture_names.append(names[0])
        material_colors.append(material_values[:4])

    models = []
    for _ in range(model_count):
        reader.read(64)
        vertex_count = reader.u32()
        reader.read(24)
        frames = []
        for _ in range(reader.u32()):
            reader.read(4)
            frame = []
            for _ in range(vertex_count):
                x, y, z, _normal_phi, _normal_theta = reader.unpack("3h2B")
                frame.append((-x, y, -z))
            frames.append(frame)
        texcoords = [
            reader.unpack("2f") for _ in range(reader.u32())
        ]
        triangles = []
        for _ in range(reader.u32()):
            material_id = reader.u32()
            if material_id >= texture_count:
                raise ValueError(
                    f"MV3 material index is out of range: {material_id}"
                )
            for _ in range(reader.u32()):
                indices = reader.unpack("3H")
                texcoord_indices = reader.unpack("3H")
                triangles.append(
                    (indices, texcoord_indices, material_id)
                )
            reader.read(reader.u32() * 4)
        models.append(Mv3Model(frames, texcoords, triangles))

    if reader.position != len(data):
        raise ValueError(f"MV3 parser left {len(data) - reader.position} bytes")
    return Mv3File(duration, texture_names, material_colors, models)
