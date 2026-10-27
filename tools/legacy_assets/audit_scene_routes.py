#!/usr/bin/env python3
"""Audit original SCN trigger nodes against converted LoadScene bytecode."""

from __future__ import annotations

import argparse
from collections import deque
import json
import struct
from dataclasses import asdict, dataclass, replace
from pathlib import Path
from typing import Iterable

from pack_scene import (
    NAV_CELL,
    NAV_LAYER,
    SCENE_SECTOR,
    SCN_NODE,
    SCN_WAYPOINT,
)
from pack_script import SCRIPT_INSTRUCTION, SCRIPT_PROCEDURE
from pal3_pack import MAGIC_SCENE, MAGIC_SCRIPT, SectionType, parse_pack
from pal3_storage import decode_storage_blob


LOAD_SCENE_OPCODE = 63
ROLE_SET_POS_OPCODE = 21
ROLE_SET_LAYER_OPCODE = 203
OBJECT_NOT_LOAD_OPCODE = 158
OPERAND_INTEGER = 0
OPERAND_STRING = 2
CARRIER_EXIT_DISTANCE_UNITS = 72


@dataclass(frozen=True)
class SceneLoad:
    procedure_id: int
    source_pc: int
    target_scene: str
    target_subscene: str
    landing_nav_x: int | None
    landing_nav_z: int | None
    landing_nav_layer: int
    object_load_hint_ids: tuple[int, ...]


@dataclass(frozen=True)
class RouteEdge:
    source_scene: str
    source_subscene: str
    node_id: int
    nav_layer: int
    procedure_id: int
    target_scene: str
    target_subscene: str
    landing_nav_x: int | None
    landing_nav_z: int | None
    landing_nav_layer: int
    trigger_min_x: int
    trigger_min_z: int
    trigger_max_x: int
    trigger_max_z: int
    object_load_hint_ids: tuple[int, ...]
    reverse_procedures: tuple[int, ...]
    paired_reverse_procedure: int | None


@dataclass(frozen=True)
class SceneTrigger:
    object_id: int
    nav_layer: int
    procedure_id: int
    minimum_x: int
    minimum_z: int
    maximum_x: int
    maximum_z: int


@dataclass(frozen=True)
class NavLayerGrid:
    origin_x_q16: int
    origin_z_q16: int
    step_x_q16: int
    step_z_q16: int
    width: int
    height: int
    heights: tuple[int, ...]
    walkable: tuple[bool, ...]

    def contains(self, x: int, z: int) -> bool:
        return 0 <= x < self.width and 0 <= z < self.height

    def is_walkable(self, x: int, z: int) -> bool:
        return self.contains(x, z) and self.walkable[
            z * self.width + x
        ]

    def world_to_cell(
        self, world_x_q16: int, world_z_q16: int
    ) -> tuple[int, int] | None:
        relative_x = world_x_q16 - self.origin_x_q16
        relative_z = world_z_q16 - self.origin_z_q16
        if relative_x < 0 or relative_z < 0:
            return None
        x = relative_x // self.step_x_q16
        z = relative_z // self.step_z_q16
        if not self.contains(x, z):
            return None
        return x, z


@dataclass(frozen=True)
class CarrierBridge:
    object_id: int
    nav_layer: int
    first_nav_x: int | None
    first_nav_z: int | None
    first_component: int | None
    first_lift_object_id: int | None
    last_nav_x: int | None
    last_nav_z: int | None
    last_component: int | None
    last_lift_object_id: int | None
    status: str


@dataclass(frozen=True)
class LiftBridge:
    object_id: int
    source_nav_layer: int
    target_nav_layer: int
    target_components: tuple[int, ...]
    controller_object_ids: tuple[int, ...]
    controller_components: tuple[int, ...]
    carried_controller_object_id: int | None
    initial_active: bool
    status: str


@dataclass(frozen=True)
class SceneTopology:
    nav_layers: tuple[NavLayerGrid, ...]
    component_ids: tuple[tuple[int, ...], ...]
    carrier_bridges: tuple[CarrierBridge, ...]
    lift_bridges: tuple[LiftBridge, ...]


@dataclass(frozen=True)
class StaticRouteCheck:
    incoming_procedure_id: int
    subscene: str
    landing_nav_x: int | None
    landing_nav_z: int | None
    landing_nav_layer: int
    outgoing_node_id: int
    outgoing_procedure_id: int
    outgoing_nav_layer: int
    route_relation: str
    landing_component: int | None
    outgoing_components: tuple[int, ...]
    status: str
    shortest_cell_distance: int | None
    assisting_object_ids: tuple[int, ...]
    assisting_object_types: tuple[str, ...]


def _cstring(data: memoryview, offset: int) -> str:
    if offset < 0 or offset >= len(data):
        raise ValueError(f"string offset outside constants: {offset}")
    raw = bytes(data[offset:]).split(b"\0", 1)[0]
    return raw.decode("utf-8")


def _operand_kind(kinds: int, index: int) -> int:
    return (kinds >> (index * 2)) & 3


def _signed_operand(value: int) -> int:
    return struct.unpack("<i", struct.pack("<I", value))[0]


def decode_scene_loads(script_data: bytes) -> dict[int, tuple[SceneLoad, ...]]:
    pack = parse_pack(decode_storage_blob(script_data), MAGIC_SCRIPT)
    procedures = pack.section(SectionType.SCRIPT_PROCEDURES)
    instructions = pack.section(SectionType.SCRIPT_CODE)
    constants = pack.section(SectionType.SCRIPT_CONSTANTS).data
    result: dict[int, tuple[SceneLoad, ...]] = {}

    for procedure_index in range(procedures.count):
        values = SCRIPT_PROCEDURE.unpack_from(
            procedures.data, procedure_index * procedures.stride
        )
        procedure_id, first_instruction, instruction_count = values[:3]
        loads: list[SceneLoad] = []
        pending_load: int | None = None
        object_load_hint_ids: list[int] = []
        for local_index in range(instruction_count):
            instruction = SCRIPT_INSTRUCTION.unpack_from(
                instructions.data,
                (first_instruction + local_index) * instructions.stride,
            )
            opcode, _, operand_count, kinds, source_pc, *operands = instruction
            if opcode == LOAD_SCENE_OPCODE:
                if operand_count != 2 or any(
                    _operand_kind(kinds, index) != OPERAND_STRING
                    for index in range(2)
                ):
                    raise ValueError(
                        f"procedure {procedure_id} has malformed LoadScene"
                    )
                loads.append(
                    SceneLoad(
                        procedure_id=procedure_id,
                        source_pc=source_pc,
                        target_scene=_cstring(constants, operands[0]),
                        target_subscene=_cstring(constants, operands[1]),
                        landing_nav_x=None,
                        landing_nav_z=None,
                        landing_nav_layer=0,
                        object_load_hint_ids=tuple(
                            dict.fromkeys(object_load_hint_ids)
                        ),
                    )
                )
                object_load_hint_ids.clear()
                pending_load = len(loads) - 1
            elif opcode == OBJECT_NOT_LOAD_OPCODE:
                if (
                    operand_count != 1
                    or _operand_kind(kinds, 0) != OPERAND_INTEGER
                ):
                    raise ValueError(
                        f"procedure {procedure_id} has malformed "
                        "ObjNotLoad"
                    )
                object_load_hint_ids.append(
                    _signed_operand(operands[0])
                )
            elif (
                opcode == ROLE_SET_LAYER_OPCODE
                and pending_load is not None
            ):
                if operand_count != 2 or any(
                    _operand_kind(kinds, index) != OPERAND_INTEGER
                    for index in range(2)
                ):
                    raise ValueError(
                        f"procedure {procedure_id} has malformed "
                        "RoleSetLayer after LoadScene"
                    )
                if _signed_operand(operands[0]) == -1:
                    loads[pending_load] = replace(
                        loads[pending_load],
                        landing_nav_layer=_signed_operand(operands[1]),
                    )
            elif opcode == ROLE_SET_POS_OPCODE and pending_load is not None:
                if (
                    operand_count != 3
                    or any(
                        _operand_kind(kinds, index) != OPERAND_INTEGER
                        for index in range(3)
                    )
                ):
                    raise ValueError(
                        f"procedure {procedure_id} has malformed "
                        "RoleSetPos after LoadScene"
                    )
                if _signed_operand(operands[0]) == -1:
                    load = loads[pending_load]
                    loads[pending_load] = replace(
                        load,
                        landing_nav_x=_signed_operand(operands[1]),
                        landing_nav_z=_signed_operand(operands[2]),
                    )
                    pending_load = None
        if loads:
            result[procedure_id] = tuple(loads)
    return result


def decode_trigger_nodes(scene_data: bytes) -> tuple[SceneTrigger, ...]:
    pack = parse_pack(decode_storage_blob(scene_data), MAGIC_SCENE)
    nodes = pack.section(SectionType.SCENE_NODES)
    if nodes.stride != SCN_NODE.size:
        raise ValueError("scene node stride does not match P3S v1")
    result = []
    for node_index in range(nodes.count):
        values = SCN_NODE.unpack_from(nodes.data, node_index * nodes.stride)
        if values[6] == 1 and values[22] != 0:
            result.append(
                SceneTrigger(
                    object_id=values[0],
                    nav_layer=values[5],
                    procedure_id=values[22],
                    minimum_x=values[12],
                    minimum_z=values[13],
                    maximum_x=values[14],
                    maximum_z=values[15],
                )
            )
    return tuple(result)


def decode_trigger_procedures(
    scene_data: bytes,
) -> tuple[tuple[int, int, int], ...]:
    return tuple(
        (trigger.object_id, trigger.nav_layer, trigger.procedure_id)
        for trigger in decode_trigger_nodes(scene_data)
    )


def _decode_nav_layers_from_pack(pack: object) -> tuple[NavLayerGrid, ...]:
    layers = pack.section(SectionType.SCENE_NAV_LAYERS)
    cells = pack.section(SectionType.SCENE_NAV_CELLS)
    if layers.stride != NAV_LAYER.size or cells.stride != NAV_CELL.size:
        raise ValueError("scene NAV stride does not match P3S v1")
    result = []
    for layer_index in range(layers.count):
        values = NAV_LAYER.unpack_from(
            layers.data, layer_index * layers.stride
        )
        width, height, first_cell, cell_count = values[4:]
        if (
            width <= 0
            or height <= 0
            or width * height != cell_count
            or first_cell > cells.count
            or cell_count > cells.count - first_cell
        ):
            raise ValueError(
                f"scene NAV layer {layer_index} has invalid bounds"
            )
        decoded_cells = tuple(
            NAV_CELL.unpack_from(
                cells.data,
                (first_cell + cell_index) * cells.stride,
            )
            for cell_index in range(cell_count)
        )
        result.append(
            NavLayerGrid(
                origin_x_q16=values[0],
                origin_z_q16=values[1],
                step_x_q16=values[2],
                step_z_q16=values[3],
                width=width,
                height=height,
                heights=tuple(cell[0] for cell in decoded_cells),
                walkable=tuple(cell[1] != 0 for cell in decoded_cells),
            )
        )
    return tuple(result)


def decode_nav_layers(scene_data: bytes) -> tuple[NavLayerGrid, ...]:
    pack = parse_pack(decode_storage_blob(scene_data), MAGIC_SCENE)
    return _decode_nav_layers_from_pack(pack)


def nav_component_ids(layer: NavLayerGrid) -> tuple[int, ...]:
    components = [-1] * (layer.width * layer.height)
    next_component = 0
    for seed in range(len(components)):
        if not layer.walkable[seed] or components[seed] >= 0:
            continue
        components[seed] = next_component
        queue = deque((seed,))
        while queue:
            cell = queue.popleft()
            x = cell % layer.width
            z = cell // layer.width
            for next_x, next_z in (
                (x - 1, z),
                (x + 1, z),
                (x, z - 1),
                (x, z + 1),
            ):
                if not layer.contains(next_x, next_z):
                    continue
                next_cell = next_z * layer.width + next_x
                if (
                    components[next_cell] >= 0
                    or not layer.walkable[next_cell]
                ):
                    continue
                components[next_cell] = next_component
                queue.append(next_cell)
        next_component += 1
    return tuple(components)


def _truncating_divide(numerator: int, denominator: int) -> int:
    if denominator <= 0:
        raise ValueError("denominator must be positive")
    result = abs(numerator) // denominator
    return -result if numerator < 0 else result


def _carrier_exit_position(
    edge: tuple[int, int, int], previous: tuple[int, int, int]
) -> tuple[int, int]:
    delta_x = (edge[0] - previous[0]) >> 16
    delta_z = (edge[2] - previous[2]) >> 16
    absolute_x = abs(delta_x)
    absolute_z = abs(delta_z)
    if absolute_x >= absolute_z:
        length = absolute_x + absolute_z * 3 // 8
    else:
        length = absolute_z + absolute_x * 3 // 8
    if length == 0:
        return edge[0], edge[2]
    return (
        edge[0]
        + _truncating_divide(
            delta_x * CARRIER_EXIT_DISTANCE_UNITS, length
        )
        * 65536,
        edge[2]
        + _truncating_divide(
            delta_z * CARRIER_EXIT_DISTANCE_UNITS, length
        )
        * 65536,
    )


def _carrier_dock(
    layer: NavLayerGrid,
    components: tuple[int, ...],
    world_x_q16: int,
    world_z_q16: int,
) -> tuple[int | None, int | None, int | None]:
    cell = layer.world_to_cell(world_x_q16, world_z_q16)
    if cell is None or not layer.is_walkable(*cell):
        return None, None, None
    x, z = cell
    component = components[z * layer.width + x]
    if component < 0:
        return None, None, None
    return x, z, component


def _optional_section(pack: object, section_type: int) -> object | None:
    matches = [
        section
        for section in pack.sections
        if section.type == int(section_type)
    ]
    if len(matches) > 1:
        raise ValueError(
            f"expected at most one section {int(section_type):#x}, "
            f"found {len(matches)}"
        )
    return matches[0] if matches else None


def _decode_lift_sectors(
    pack: object, nodes: object
) -> dict[int, tuple[tuple[int, int, int, int, int], ...]]:
    lift_ids = set()
    for node_index in range(nodes.count):
        values = SCN_NODE.unpack_from(
            nodes.data, node_index * nodes.stride
        )
        if values[4] == 22:
            lift_ids.add(values[0])
    sectors = _optional_section(pack, SectionType.SCENE_SECTORS)
    if sectors is None:
        return {}
    if sectors.stride != SCENE_SECTOR.size:
        raise ValueError("scene sector stride does not match P3S v1")
    result: dict[int, list[tuple[int, int, int, int, int]]] = {}
    for sector_index in range(sectors.count):
        values = SCENE_SECTOR.unpack_from(
            sectors.data, sector_index * sectors.stride
        )
        object_id = values[8]
        if object_id not in lift_ids:
            continue
        result.setdefault(object_id, []).append(
            (values[0], values[2], values[3], values[5], values[4])
        )
    return {
        object_id: tuple(bounds)
        for object_id, bounds in result.items()
    }


def _dynamic_lift_dock(
    lift_sectors: dict[
        int, tuple[tuple[int, int, int, int, int], ...]
    ],
    world_x_q16: int,
    world_y_q16: int,
    world_z_q16: int,
) -> int | None:
    world_x = world_x_q16 >> 16
    world_y = world_y_q16 >> 16
    world_z = world_z_q16 >> 16
    matches = {
        object_id
        for object_id, sectors in lift_sectors.items()
        for minimum_x, minimum_z, maximum_x, maximum_z, maximum_y in sectors
        if minimum_x <= world_x <= maximum_x
        and minimum_z <= world_z <= maximum_z
        and abs(world_y - maximum_y) <= 8
    }
    if len(matches) > 1:
        raise ValueError(
            "carrier endpoint overlaps more than one lift: "
            + ",".join(str(value) for value in sorted(matches))
        )
    return next(iter(matches), None)


def _lift_target_components(
    layer: NavLayerGrid,
    components: tuple[int, ...],
    sectors: tuple[tuple[int, int, int, int, int], ...],
    vertical_offset: int,
) -> tuple[int, ...]:
    margin = (
        max(layer.step_x_q16, layer.step_z_q16) + 65535
    ) // 65536
    result = set()
    for cell_index, walkable in enumerate(layer.walkable):
        if not walkable:
            continue
        x = cell_index % layer.width
        z = cell_index // layer.width
        world_x = (
            layer.origin_x_q16 + x * layer.step_x_q16
        ) >> 16
        world_z = (
            layer.origin_z_q16 + z * layer.step_z_q16
        ) >> 16
        height = layer.heights[cell_index]
        for (
            minimum_x,
            minimum_z,
            maximum_x,
            maximum_z,
            maximum_y,
        ) in sectors:
            if (
                minimum_x - margin <= world_x <= maximum_x + margin
                and minimum_z - margin
                <= world_z
                <= maximum_z + margin
                and abs(height - (maximum_y + vertical_offset)) <= 8
            ):
                component = components[cell_index]
                if component >= 0:
                    result.add(component)
                break
    return tuple(sorted(result))


def _decode_lift_bridges_from_pack(
    nodes: object,
    layers: tuple[NavLayerGrid, ...],
    component_layers: tuple[tuple[int, ...], ...],
    lift_sectors: dict[
        int, tuple[tuple[int, int, int, int, int], ...]
    ],
) -> tuple[LiftBridge, ...]:
    node_values = tuple(
        SCN_NODE.unpack_from(nodes.data, index * nodes.stride)
        for index in range(nodes.count)
    )
    switches_by_lift: dict[int, list[int]] = {}
    nodes_by_id = {values[0]: values for values in node_values}
    for values in node_values:
        if values[4] == 23 and values[24] != 0xFFFF:
            switches_by_lift.setdefault(values[24], []).append(values[0])
    bridges = []
    for values in node_values:
        if values[4] != 22:
            continue
        object_id = values[0]
        source_layer = values[5]
        target_layer = values[17]
        if source_layer >= len(layers) or target_layer >= len(layers):
            raise ValueError(
                f"lift {object_id} has invalid NAV layer transition"
            )
        vertical_offset = (
            values[16] * 65536 - values[9]
        ) >> 16
        target_components = _lift_target_components(
            layers[target_layer],
            component_layers[target_layer],
            lift_sectors.get(object_id, ()),
            vertical_offset,
        )
        controllers = tuple(sorted(switches_by_lift.get(object_id, ())))
        controller_components = set()
        for controller_id in controllers:
            controller = nodes_by_id[controller_id]
            controller_layer = controller[5]
            if controller_layer >= len(layers):
                continue
            cell = layers[controller_layer].world_to_cell(
                controller[8], controller[10]
            )
            if cell is None or not layers[controller_layer].is_walkable(
                *cell
            ):
                continue
            component = component_layers[controller_layer][
                cell[1] * layers[controller_layer].width + cell[0]
            ]
            if component >= 0 and controller_layer == target_layer:
                controller_components.add(component)
        carried_controller = (
            values[18]
            if values[18] in controllers and values[18] != 0
            else None
        )
        if source_layer != target_layer and target_components:
            status = "nav-layer-bridge"
        elif len(target_components) >= 2:
            status = "static-component-bridge"
        elif target_components:
            status = "single-static-component"
        else:
            status = "unresolved-dock"
        bridges.append(
            LiftBridge(
                object_id=object_id,
                source_nav_layer=source_layer,
                target_nav_layer=target_layer,
                target_components=target_components,
                controller_object_ids=controllers,
                controller_components=tuple(
                    sorted(controller_components)
                ),
                carried_controller_object_id=carried_controller,
                initial_active=bool(values[3]),
                status=status,
            )
        )
    return tuple(bridges)


def _decode_carrier_bridges_from_pack(
    pack: object,
    layers: tuple[NavLayerGrid, ...],
    component_layers: tuple[tuple[int, ...], ...],
) -> tuple[CarrierBridge, ...]:
    nodes = pack.section(SectionType.SCENE_NODES)
    waypoints = pack.section(SectionType.SCENE_WAYPOINTS)
    if nodes.stride != SCN_NODE.size:
        raise ValueError("scene node stride does not match P3S v1")
    if waypoints.stride != SCN_WAYPOINT.size:
        raise ValueError("scene waypoint stride does not match P3S v1")
    lift_sectors = _decode_lift_sectors(pack, nodes)
    bridges = []
    for node_index in range(nodes.count):
        values = SCN_NODE.unpack_from(
            nodes.data, node_index * nodes.stride
        )
        if values[4] != 5 or values[25] < 2:
            continue
        nav_layer = values[5]
        first_waypoint = values[26]
        waypoint_count = values[25]
        if (
            nav_layer >= len(layers)
            or first_waypoint > waypoints.count
            or waypoint_count > waypoints.count - first_waypoint
        ):
            raise ValueError(
                f"carrier {values[0]} has invalid layer or waypoints"
            )
        path = tuple(
            SCN_WAYPOINT.unpack_from(
                waypoints.data,
                (first_waypoint + path_index) * waypoints.stride,
            )
            for path_index in range(waypoint_count)
        )
        first_position = _carrier_exit_position(path[0], path[1])
        last_position = _carrier_exit_position(path[-1], path[-2])
        first_x, first_z, first_component = _carrier_dock(
            layers[nav_layer],
            component_layers[nav_layer],
            *first_position,
        )
        last_x, last_z, last_component = _carrier_dock(
            layers[nav_layer],
            component_layers[nav_layer],
            *last_position,
        )
        first_lift = (
            None
            if first_component is not None
            else _dynamic_lift_dock(
                lift_sectors,
                first_position[0],
                path[0][1],
                first_position[1],
            )
        )
        last_lift = (
            None
            if last_component is not None
            else _dynamic_lift_dock(
                lift_sectors,
                last_position[0],
                path[-1][1],
                last_position[1],
            )
        )
        if (
            (first_component is None and first_lift is None)
            or (last_component is None and last_lift is None)
        ):
            status = "unresolved-dock"
        elif first_lift is not None or last_lift is not None:
            status = "dynamic-lift-bridge"
        elif first_component == last_component:
            status = "same-static-component"
        else:
            status = "static-component-bridge"
        bridges.append(
            CarrierBridge(
                object_id=values[0],
                nav_layer=nav_layer,
                first_nav_x=first_x,
                first_nav_z=first_z,
                first_component=first_component,
                first_lift_object_id=first_lift,
                last_nav_x=last_x,
                last_nav_z=last_z,
                last_component=last_component,
                last_lift_object_id=last_lift,
                status=status,
            )
        )
    return tuple(bridges)


def decode_scene_topology(scene_data: bytes) -> SceneTopology:
    pack = parse_pack(decode_storage_blob(scene_data), MAGIC_SCENE)
    layers = _decode_nav_layers_from_pack(pack)
    component_layers = tuple(nav_component_ids(layer) for layer in layers)
    nodes = pack.section(SectionType.SCENE_NODES)
    lift_sectors = _decode_lift_sectors(pack, nodes)
    return SceneTopology(
        nav_layers=layers,
        component_ids=component_layers,
        carrier_bridges=_decode_carrier_bridges_from_pack(
            pack, layers, component_layers
        ),
        lift_bridges=_decode_lift_bridges_from_pack(
            nodes, layers, component_layers, lift_sectors
        ),
    )


def decode_carrier_bridges(scene_data: bytes) -> tuple[CarrierBridge, ...]:
    return decode_scene_topology(scene_data).carrier_bridges


def shortest_nav_distance(
    layer: NavLayerGrid,
    start_x: int,
    start_z: int,
    minimum_x: int,
    minimum_z: int,
    maximum_x: int,
    maximum_z: int,
) -> int | None:
    if not layer.is_walkable(start_x, start_z):
        return None
    target_cells = {
        (x, z)
        for z in range(max(minimum_z, 0), min(maximum_z, layer.height - 1) + 1)
        for x in range(max(minimum_x, 0), min(maximum_x, layer.width - 1) + 1)
        if layer.is_walkable(x, z)
    }
    if not target_cells:
        return None
    queue = deque(((start_x, start_z, 0),))
    visited = {(start_x, start_z)}
    while queue:
        x, z, distance = queue.popleft()
        if (x, z) in target_cells:
            return distance
        for next_x, next_z in (
            (x - 1, z),
            (x + 1, z),
            (x, z - 1),
            (x, z + 1),
        ):
            if (
                (next_x, next_z) in visited
                or not layer.is_walkable(next_x, next_z)
            ):
                continue
            visited.add((next_x, next_z))
            queue.append((next_x, next_z, distance + 1))
    return None


def build_route_graph(
    script_data: bytes,
    scenes: Iterable[tuple[str, bytes]],
    scene_code: str,
) -> tuple[RouteEdge, ...]:
    loads = decode_scene_loads(script_data)
    raw_edges: list[RouteEdge] = []
    for subscene, scene_data in scenes:
        for trigger in decode_trigger_nodes(scene_data):
            for load in loads.get(trigger.procedure_id, ()):
                raw_edges.append(
                    RouteEdge(
                        source_scene=scene_code,
                        source_subscene=subscene,
                        node_id=trigger.object_id,
                        nav_layer=trigger.nav_layer,
                        procedure_id=trigger.procedure_id,
                        target_scene=load.target_scene,
                        target_subscene=load.target_subscene,
                        landing_nav_x=load.landing_nav_x,
                        landing_nav_z=load.landing_nav_z,
                        landing_nav_layer=load.landing_nav_layer,
                        trigger_min_x=trigger.minimum_x,
                        trigger_min_z=trigger.minimum_z,
                        trigger_max_x=trigger.maximum_x,
                        trigger_max_z=trigger.maximum_z,
                        object_load_hint_ids=load.object_load_hint_ids,
                        reverse_procedures=(),
                        paired_reverse_procedure=None,
                    )
                )

    edges = []
    for edge in raw_edges:
        reverse_candidates = tuple(
            candidate
            for candidate in raw_edges
            if candidate.source_scene.casefold()
            == edge.target_scene.casefold()
            and candidate.source_subscene.casefold()
            == edge.target_subscene.casefold()
            and candidate.target_scene.casefold()
            == edge.source_scene.casefold()
            and candidate.target_subscene.casefold()
            == edge.source_subscene.casefold()
        )
        reverse = tuple(
            sorted({candidate.procedure_id for candidate in reverse_candidates})
        )
        paired_reverse_procedure = _paired_reverse_procedure(
            edge, reverse_candidates
        )
        edges.append(
            RouteEdge(
                **{
                    **asdict(edge),
                    "reverse_procedures": reverse,
                    "paired_reverse_procedure": paired_reverse_procedure,
                }
            )
        )
    return tuple(
        sorted(
            edges,
            key=lambda edge: (
                int(edge.source_subscene)
                if edge.source_subscene.isdigit()
                else 0x7FFFFFFF,
                edge.source_subscene,
                edge.node_id,
                edge.procedure_id,
                edge.target_scene,
                edge.target_subscene,
            ),
        )
    )


def _trigger_gap(
    nav_x: int | None, nav_z: int | None, trigger: RouteEdge
) -> tuple[int, int]:
    if nav_x is None or nav_z is None:
        return 0x7FFFFFFF, 0x7FFFFFFF
    delta_x = max(
        trigger.trigger_min_x - nav_x,
        0,
        nav_x - trigger.trigger_max_x,
    )
    delta_z = max(
        trigger.trigger_min_z - nav_z,
        0,
        nav_z - trigger.trigger_max_z,
    )
    return max(delta_x, delta_z), delta_x + delta_z


def _reverse_pair_score(
    edge: RouteEdge, candidate: RouteEdge
) -> tuple[int, int, int, int]:
    """Prefer the reciprocal trigger nearest both scene landing points."""
    layer_mismatches = int(
        edge.landing_nav_layer != candidate.nav_layer
    ) + int(candidate.landing_nav_layer != edge.nav_layer)
    forward_gap = _trigger_gap(
        edge.landing_nav_x, edge.landing_nav_z, candidate
    )
    reverse_gap = _trigger_gap(
        candidate.landing_nav_x, candidate.landing_nav_z, edge
    )
    return (
        layer_mismatches,
        forward_gap[0] + reverse_gap[0],
        forward_gap[1] + reverse_gap[1],
        candidate.procedure_id,
    )


def _paired_reverse_procedure(
    edge: RouteEdge, candidates: Iterable[RouteEdge]
) -> int | None:
    paired = min(
        candidates,
        key=lambda candidate: _reverse_pair_score(edge, candidate),
        default=None,
    )
    return paired.procedure_id if paired is not None else None


def _trigger_components(
    layer: NavLayerGrid,
    components: tuple[int, ...],
    minimum_x: int,
    minimum_z: int,
    maximum_x: int,
    maximum_z: int,
) -> tuple[int, ...]:
    return tuple(
        sorted(
            {
                components[z * layer.width + x]
                for z in range(
                    max(minimum_z, 0),
                    min(maximum_z, layer.height - 1) + 1,
                )
                for x in range(
                    max(minimum_x, 0),
                    min(maximum_x, layer.width - 1) + 1,
                )
                if layer.is_walkable(x, z)
                and components[z * layer.width + x] >= 0
            }
        )
    )


def _object_component_path(
    carrier_bridges: tuple[CarrierBridge, ...],
    lift_bridges: tuple[LiftBridge, ...],
    nav_layer: int,
    start_component: int,
    target_components: tuple[int, ...],
) -> tuple[tuple[int, ...], tuple[str, ...]] | None:
    targets = set(target_components)
    if start_component in targets:
        return (), ()
    reachable = {start_component}
    objects: list[int] = []
    object_types: list[str] = []
    used_carriers = set()
    used_lifts = set()
    relevant_carriers = tuple(
        sorted(
            (
                bridge
                for bridge in carrier_bridges
                if bridge.nav_layer == nav_layer
                and bridge.first_component is not None
                and bridge.last_component is not None
                and bridge.first_component != bridge.last_component
            ),
            key=lambda bridge: bridge.object_id,
        )
    )
    relevant_lifts = tuple(
        sorted(
            (
                bridge
                for bridge in lift_bridges
                if bridge.source_nav_layer == nav_layer
                and bridge.target_nav_layer == nav_layer
                and len(bridge.target_components) >= 2
            ),
            key=lambda bridge: bridge.object_id,
        )
    )
    while True:
        changed = False
        for bridge in relevant_carriers:
            if bridge.object_id in used_carriers:
                continue
            first_reachable = bridge.first_component in reachable
            last_reachable = bridge.last_component in reachable
            if first_reachable == last_reachable:
                continue
            reachable.add(
                bridge.last_component
                if first_reachable
                else bridge.first_component
            )
            used_carriers.add(bridge.object_id)
            objects.append(bridge.object_id)
            object_types.append("carrier")
            changed = True
        for bridge in relevant_lifts:
            if bridge.object_id in used_lifts:
                continue
            controller_reachable = (
                bridge.initial_active
                or bool(
                    reachable.intersection(bridge.controller_components)
                )
            )
            platform_reachable = bool(
                reachable.intersection(bridge.target_components)
            )
            if not controller_reachable or not platform_reachable:
                continue
            before = len(reachable)
            reachable.update(bridge.target_components)
            if len(reachable) == before:
                continue
            used_lifts.add(bridge.object_id)
            objects.append(bridge.object_id)
            object_types.append("lift")
            changed = True
        if reachable.intersection(targets):
            return tuple(objects), tuple(object_types)
        if not changed:
            return None


def _physical_component_path(
    carrier_bridges: tuple[CarrierBridge, ...],
    lift_bridges: tuple[LiftBridge, ...],
    nav_layer: int,
    start_component: int,
    target_components: tuple[int, ...],
) -> tuple[tuple[int, ...], tuple[str, ...]] | None:
    targets = set(target_components)
    adjacency: dict[int, list[tuple[int, int, str]]] = {}
    for bridge in carrier_bridges:
        if (
            bridge.nav_layer != nav_layer
            or bridge.first_component is None
            or bridge.last_component is None
            or bridge.first_component == bridge.last_component
        ):
            continue
        adjacency.setdefault(bridge.first_component, []).append(
            (bridge.last_component, bridge.object_id, "carrier")
        )
        adjacency.setdefault(bridge.last_component, []).append(
            (bridge.first_component, bridge.object_id, "carrier")
        )
    for bridge in lift_bridges:
        if (
            bridge.source_nav_layer != nav_layer
            or bridge.target_nav_layer != nav_layer
            or len(bridge.target_components) < 2
        ):
            continue
        for index, source in enumerate(bridge.target_components):
            for target in bridge.target_components[index + 1:]:
                adjacency.setdefault(source, []).append(
                    (target, bridge.object_id, "lift")
                )
                adjacency.setdefault(target, []).append(
                    (source, bridge.object_id, "lift")
                )
    queue = deque((start_component,))
    previous: dict[int, tuple[int, int, str] | None] = {
        start_component: None
    }
    found = start_component if start_component in targets else None
    while queue and found is None:
        component = queue.popleft()
        for next_component, object_id, object_type in adjacency.get(
            component, ()
        ):
            if next_component in previous:
                continue
            previous[next_component] = (
                component, object_id, object_type
            )
            if next_component in targets:
                found = next_component
                break
            queue.append(next_component)
    if found is None:
        return None
    objects = []
    object_types = []
    while previous[found] is not None:
        prior, object_id, object_type = previous[found]
        objects.append(object_id)
        object_types.append(object_type)
        found = prior
    return tuple(reversed(objects)), tuple(reversed(object_types))


def build_static_route_checks(
    script_data: bytes,
    scenes: Iterable[tuple[str, bytes]],
    scene_code: str,
    route_edges: Iterable[RouteEdge] | None = None,
    scene_topologies: dict[str, SceneTopology] | None = None,
) -> tuple[StaticRouteCheck, ...]:
    scene_list = tuple(scenes)
    scene_data = dict(scene_list)
    edges = tuple(route_edges) if route_edges is not None else (
        build_route_graph(script_data, scene_list, scene_code)
    )
    outgoing_by_subscene: dict[str, list[RouteEdge]] = {}
    for edge in edges:
        outgoing_by_subscene.setdefault(edge.source_subscene, []).append(
            edge
        )
    topology_cache = dict(scene_topologies or {})
    checks = []
    for incoming in edges:
        if (
            incoming.target_scene.casefold() != scene_code.casefold()
            or incoming.target_subscene not in scene_data
        ):
            continue
        for outgoing in outgoing_by_subscene.get(
            incoming.target_subscene, ()
        ):
            status = "static-unreachable"
            distance = None
            landing_component = None
            outgoing_components: tuple[int, ...] = ()
            assisting_object_ids: tuple[int, ...] = ()
            assisting_object_types: tuple[str, ...] = ()
            if (
                outgoing.procedure_id
                == incoming.paired_reverse_procedure
            ):
                route_relation = "paired-reverse"
            elif outgoing.procedure_id in incoming.reverse_procedures:
                route_relation = "unpaired-reverse"
            else:
                route_relation = "alternate-exit"
            if (
                incoming.landing_nav_x is None
                or incoming.landing_nav_z is None
            ):
                status = "missing-landing"
            elif incoming.landing_nav_layer != outgoing.nav_layer:
                status = "different-nav-layer"
            else:
                topology = topology_cache.get(incoming.target_subscene)
                if topology is None:
                    topology = decode_scene_topology(
                        scene_data[incoming.target_subscene]
                    )
                    topology_cache[incoming.target_subscene] = topology
                if incoming.landing_nav_layer >= len(topology.nav_layers):
                    status = "missing-nav-layer"
                else:
                    layer = topology.nav_layers[
                        incoming.landing_nav_layer
                    ]
                    components = topology.component_ids[
                        incoming.landing_nav_layer
                    ]
                    if not layer.contains(
                        incoming.landing_nav_x,
                        incoming.landing_nav_z,
                    ):
                        status = "landing-outside"
                    elif not layer.is_walkable(
                        incoming.landing_nav_x,
                        incoming.landing_nav_z,
                    ):
                        status = "landing-blocked"
                    else:
                        landing_component = components[
                            incoming.landing_nav_z * layer.width
                            + incoming.landing_nav_x
                        ]
                        outgoing_components = _trigger_components(
                            layer,
                            components,
                            outgoing.trigger_min_x,
                            outgoing.trigger_min_z,
                            outgoing.trigger_max_x,
                            outgoing.trigger_max_z,
                        )
                        distance = shortest_nav_distance(
                            layer,
                            incoming.landing_nav_x,
                            incoming.landing_nav_z,
                            outgoing.trigger_min_x,
                            outgoing.trigger_min_z,
                            outgoing.trigger_max_x,
                            outgoing.trigger_max_z,
                        )
                        if distance is not None:
                            status = "static-reachable"
                        elif landing_component >= 0:
                            object_path = _object_component_path(
                                topology.carrier_bridges,
                                topology.lift_bridges,
                                incoming.landing_nav_layer,
                                landing_component,
                                outgoing_components,
                            )
                            if object_path is not None:
                                (
                                    assisting_object_ids,
                                    assisting_object_types,
                                ) = object_path
                                status = (
                                    "lift-reachable"
                                    if "lift" in assisting_object_types
                                    else "carrier-reachable"
                                )
                            else:
                                physical_path = _physical_component_path(
                                    topology.carrier_bridges,
                                    topology.lift_bridges,
                                    incoming.landing_nav_layer,
                                    landing_component,
                                    outgoing_components,
                                )
                                if physical_path is not None:
                                    (
                                        assisting_object_ids,
                                        assisting_object_types,
                                    ) = physical_path
                                    status = "object-state-required"
            checks.append(
                StaticRouteCheck(
                    incoming_procedure_id=incoming.procedure_id,
                    subscene=incoming.target_subscene,
                    landing_nav_x=incoming.landing_nav_x,
                    landing_nav_z=incoming.landing_nav_z,
                    landing_nav_layer=incoming.landing_nav_layer,
                    outgoing_node_id=outgoing.node_id,
                    outgoing_procedure_id=outgoing.procedure_id,
                    outgoing_nav_layer=outgoing.nav_layer,
                    route_relation=route_relation,
                    landing_component=landing_component,
                    outgoing_components=outgoing_components,
                    status=status,
                    shortest_cell_distance=distance,
                    assisting_object_ids=assisting_object_ids,
                    assisting_object_types=assisting_object_types,
                )
            )
    return tuple(
        sorted(
            checks,
            key=lambda check: (
                int(check.subscene)
                if check.subscene.isdigit()
                else 0x7FFFFFFF,
                check.incoming_procedure_id,
                check.outgoing_procedure_id,
                check.outgoing_node_id,
            ),
        )
    )


def audit_assets(assets: Path, scene_code: str) -> dict[str, object]:
    script_path = assets / "script" / f"{scene_code}.p3c"
    scene_paths = sorted(
        (assets / "scene").glob(f"{scene_code}_*.p3s"),
        key=lambda path: (
            int(path.stem.split("_", 1)[1])
            if path.stem.split("_", 1)[1].isdigit()
            else 0x7FFFFFFF,
            path.name,
        ),
    )
    if not script_path.is_file():
        raise FileNotFoundError(script_path)
    if not scene_paths:
        raise FileNotFoundError(
            f"no {scene_code}_*.p3s scenes below {assets / 'scene'}"
        )
    scenes = [
        (path.stem.split("_", 1)[1], path.read_bytes())
        for path in scene_paths
    ]
    edges = build_route_graph(
        script_path.read_bytes(), scenes, scene_code
    )
    scene_topologies = {
        subscene: decode_scene_topology(scene_data)
        for subscene, scene_data in scenes
    }
    static_checks = build_static_route_checks(
        script_path.read_bytes(),
        scenes,
        scene_code,
        edges,
        scene_topologies,
    )
    nodes_by_subscene: dict[str, dict[int, tuple[int, int]]] = {}
    for subscene, scene_data in scenes:
        scene_pack = parse_pack(
            decode_storage_blob(scene_data), MAGIC_SCENE
        )
        node_section = scene_pack.section(SectionType.SCENE_NODES)
        if node_section.stride != SCN_NODE.size:
            raise ValueError("scene node stride does not match P3S v1")
        target_nodes = {}
        for node_index in range(node_section.count):
            values = SCN_NODE.unpack_from(
                node_section.data,
                node_index * node_section.stride,
            )
            target_nodes[values[0]] = (values[4], values[6])
        nodes_by_subscene[subscene] = target_nodes
    interactive_load_hints = []
    for edge in edges:
        if edge.target_scene.casefold() != scene_code.casefold():
            continue
        target_nodes = nodes_by_subscene.get(edge.target_subscene, {})
        for object_id in edge.object_load_hint_ids:
            node = target_nodes.get(object_id)
            if node is None or (
                node[0] not in (5, 22, 23) and node[1] == 0
            ):
                continue
            interactive_load_hints.append(
                {
                    "procedure_id": edge.procedure_id,
                    "target_subscene": edge.target_subscene,
                    "object_id": object_id,
                    "node_type": node[0],
                    "trigger_type": node[1],
                }
            )
    triggers = [
        trigger
        for _, data in scenes
        for trigger in decode_trigger_procedures(data)
    ]
    trigger_count = len(triggers)
    resolved_procedures = {edge.procedure_id for edge in edges}
    non_load_procedures = sorted(
        {
            procedure_id
            for _, _, procedure_id in triggers
            if procedure_id not in resolved_procedures
        }
    )
    carrier_bridges = [
        {
            "subscene": subscene,
            **asdict(bridge),
        }
        for subscene, topology in scene_topologies.items()
        for bridge in topology.carrier_bridges
    ]
    lift_bridges = [
        {
            "subscene": subscene,
            **asdict(bridge),
        }
        for subscene, topology in scene_topologies.items()
        for bridge in topology.lift_bridges
    ]
    paired_reverse_checks = [
        check
        for check in static_checks
        if check.route_relation == "paired-reverse"
    ]
    proven_statuses = {
        "static-reachable",
        "carrier-reachable",
        "lift-reachable",
    }
    return {
        "scene": scene_code,
        "subscene_count": len(scenes),
        "automatic_trigger_count": trigger_count,
        "route_trigger_count": sum(
            1
            for _, _, procedure_id in triggers
            if procedure_id in resolved_procedures
        ),
        "branch_edge_count": len(edges),
        "object_load_hint_count": sum(
            len(edge.object_load_hint_ids) for edge in edges
        ),
        "interactive_object_load_hint_count": len(
            interactive_load_hints
        ),
        "paired_reverse_check_count": len(paired_reverse_checks),
        "paired_reverse_reachable_count": sum(
            check.status in proven_statuses
            for check in paired_reverse_checks
        ),
        "paired_reverse_state_required_count": sum(
            check.status == "object-state-required"
            for check in paired_reverse_checks
        ),
        "paired_reverse_unresolved_count": sum(
            check.status not in proven_statuses
            and check.status != "object-state-required"
            for check in paired_reverse_checks
        ),
        "alternate_route_check_count": sum(
            check.route_relation != "paired-reverse"
            for check in static_checks
        ),
        "static_reachable_count": sum(
            check.status == "static-reachable"
            for check in static_checks
        ),
        "carrier_reachable_count": sum(
            check.status == "carrier-reachable"
            for check in static_checks
        ),
        "lift_reachable_count": sum(
            check.status == "lift-reachable"
            for check in static_checks
        ),
        "object_state_required_count": sum(
            check.status == "object-state-required"
            for check in static_checks
        ),
        "different_nav_layer_count": sum(
            check.status == "different-nav-layer"
            for check in static_checks
        ),
        "static_unresolved_count": sum(
            check.status not in (
                "static-reachable",
                "carrier-reachable",
                "lift-reachable",
                "object-state-required",
                "different-nav-layer",
            )
            for check in static_checks
        ),
        "carrier_count": len(carrier_bridges),
        "static_component_bridge_count": sum(
            bridge["status"] == "static-component-bridge"
            for bridge in carrier_bridges
        ),
        "dynamic_lift_bridge_count": sum(
            bridge["status"] == "dynamic-lift-bridge"
            for bridge in carrier_bridges
        ),
        "unresolved_carrier_dock_count": sum(
            bridge["status"] == "unresolved-dock"
            for bridge in carrier_bridges
        ),
        "lift_count": len(lift_bridges),
        "same_layer_lift_bridge_count": sum(
            bridge["status"] == "static-component-bridge"
            for bridge in lift_bridges
        ),
        "nav_layer_lift_bridge_count": sum(
            bridge["status"] == "nav-layer-bridge"
            for bridge in lift_bridges
        ),
        "non_load_trigger_procedures": non_load_procedures,
        "edges": [asdict(edge) for edge in edges],
        "interactive_object_load_hints": interactive_load_hints,
        "carrier_bridges": carrier_bridges,
        "lift_bridges": lift_bridges,
        "static_route_checks": [
            asdict(check) for check in static_checks
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--scene", default="M17")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    report = audit_assets(args.assets.resolve(), args.scene)
    encoded = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(encoded, encoding="utf-8")
    print(encoded, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
