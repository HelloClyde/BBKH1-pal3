"""Convert decoded PAL3 SCE programs into device-native P3C packs."""

from __future__ import annotations

import struct

from pal3_pack import (
    MAGIC_SCRIPT,
    SectionPayload,
    SectionType,
    build_pack,
)
from pal3_sce import SceInstruction, SceListItem, SceProgram
from pal3_rest import RestDefinition
from pal3_shop import ShopDefinition


SCRIPT_INFO = struct.Struct("<8I")
SCRIPT_PROCEDURE = struct.Struct("<8I")
SCRIPT_INSTRUCTION = struct.Struct("<4HI6I")
SCRIPT_LOCAL = struct.Struct("<4I")
SCRIPT_REST = struct.Struct("<8I")
SCRIPT_SHOP = struct.Struct("<16I")
SCRIPT_SHOP_ITEM = struct.Struct("<I")

OPERAND_INTEGER = 0
OPERAND_FLOAT = 1
OPERAND_STRING = 2
OPERAND_LIST = 3
MAX_OPERANDS = 6


class _ConstantPool:
    def __init__(self) -> None:
        self.data = bytearray()
        self.offsets: dict[tuple[object, ...], int] = {}
        self.count = 0

    def _align4(self) -> None:
        self.data.extend(b"\0" * ((-len(self.data)) & 3))

    def add_string(self, value: str) -> int:
        encoded = value.encode("utf-8") + b"\0"
        key = ("string", encoded)
        cached = self.offsets.get(key)
        if cached is not None:
            return cached
        offset = len(self.data)
        self.data.extend(encoded)
        self.offsets[key] = offset
        self.count += 1
        return offset

    def add_blob(self, value: bytes) -> int:
        key = ("blob", value)
        cached = self.offsets.get(key)
        if cached is not None:
            return cached
        self._align4()
        offset = len(self.data)
        self.data.extend(value)
        self.offsets[key] = offset
        self.count += 1
        return offset

    def add_list(self, value: tuple[SceListItem, ...]) -> int:
        key = (
            "list",
            tuple((item.tag, item.text) for item in value),
        )
        cached = self.offsets.get(key)
        if cached is not None:
            return cached
        string_offsets = [
            self.add_string(item.text) for item in value
        ]
        self._align4()
        offset = len(self.data)
        self.data.extend(struct.pack("<I", len(value)))
        for item, string_offset in zip(value, string_offsets):
            self.data.extend(
                struct.pack("<II", item.tag, string_offset)
            )
        self.offsets[key] = offset
        self.count += 1
        return offset


def _u32_bits(value: int) -> int:
    if not -(1 << 31) <= value <= 0xFFFFFFFF:
        raise ValueError(f"SCE integer operand is outside 32 bits: {value}")
    return value & 0xFFFFFFFF


def _encode_instruction(
    instruction: SceInstruction,
    branch_targets: dict[int, int],
    constants: _ConstantPool,
) -> bytes:
    if len(instruction.operands) > MAX_OPERANDS:
        raise ValueError(
            f"SCE opcode {instruction.opcode} has more than "
            f"{MAX_OPERANDS} operands"
        )
    encoded_operands = [0] * MAX_OPERANDS
    operand_kinds = 0
    for index, operand in enumerate(instruction.operands):
        if (
            instruction.opcode in (3, 12)
            and index == 0
            and isinstance(operand, int)
        ):
            if operand not in branch_targets:
                raise ValueError(
                    f"Unresolved SCE branch target {operand} in "
                    f"procedure {instruction.procedure_id}"
                )
            operand = branch_targets[operand]

        if isinstance(operand, int):
            kind = OPERAND_INTEGER
            encoded = _u32_bits(operand)
        elif isinstance(operand, float):
            kind = OPERAND_FLOAT
            encoded = struct.unpack(
                "<I", struct.pack("<f", operand)
            )[0]
        elif isinstance(operand, str):
            kind = OPERAND_STRING
            encoded = constants.add_string(operand)
        elif isinstance(operand, tuple) and all(
            isinstance(item, SceListItem) for item in operand
        ):
            kind = OPERAND_LIST
            encoded = constants.add_list(operand)
        else:
            raise TypeError(
                f"Unsupported SCE operand for opcode "
                f"{instruction.opcode}: {operand!r}"
            )
        operand_kinds |= kind << (index * 2)
        encoded_operands[index] = encoded

    if not 0 <= instruction.opcode <= 0xFFFF:
        raise ValueError(f"SCE opcode outside u16: {instruction.opcode}")
    if not 0 <= instruction.access <= 0xFFFF:
        raise ValueError(
            f"SCE access mask outside u16: {instruction.access}"
        )
    return SCRIPT_INSTRUCTION.pack(
        instruction.opcode,
        instruction.access,
        len(instruction.operands),
        operand_kinds,
        instruction.pc,
        *encoded_operands,
    )


def encode_script_pack(
    program: SceProgram,
    source_sha256: bytes,
    rest_definitions: tuple[RestDefinition, ...] = (),
    shop_definitions: tuple[ShopDefinition, ...] = (),
) -> bytes:
    constants = _ConstantPool()
    procedure_data = bytearray()
    instruction_data = bytearray()
    local_data = bytearray()
    rest_data = bytearray()
    shop_data = bytearray()
    shop_item_data = bytearray()
    instruction_count = 0
    local_count = 0

    for procedure in program.procedures:
        first_instruction = instruction_count
        first_local = local_count
        name_offset = constants.add_string(procedure.source.name)
        for local in procedure.source.local_variables:
            payload_offset = constants.add_blob(local.payload)
            local_data.extend(
                SCRIPT_LOCAL.pack(
                    local.kind,
                    payload_offset,
                    len(local.payload),
                    0,
                )
            )
            local_count += 1

        branch_targets = {
            instruction.pc: index
            for index, instruction in enumerate(
                procedure.instructions
            )
        }
        branch_targets[len(procedure.source.code)] = len(
            procedure.instructions
        )
        for instruction in procedure.instructions:
            instruction_data.extend(
                _encode_instruction(
                    instruction,
                    branch_targets,
                    constants,
                )
            )
            instruction_count += 1

        procedure_data.extend(
            SCRIPT_PROCEDURE.pack(
                procedure.source.proc_id,
                first_instruction,
                len(procedure.instructions),
                first_local,
                len(procedure.source.local_variables),
                name_offset,
                procedure.source.source_offset,
                0,
            )
        )

    rest_paths: set[str] = set()
    for rest in sorted(
        rest_definitions, key=lambda value: value.source_path
    ):
        path = rest.source_path.replace("\\", "/").strip("/").lower()
        if not path or path in rest_paths:
            raise ValueError(
                f"duplicate or empty PAL3 rest path: {path!r}"
            )
        if not 0 <= rest.price <= 0x7FFFFFFF:
            raise ValueError("PAL3 rest price is outside s32")
        if not 0 <= rest.npc_id <= 0xFFFFFFFF:
            raise ValueError("PAL3 rest NPC ID is outside u32")
        rest_paths.add(path)
        rest_data.extend(
            SCRIPT_REST.pack(
                constants.add_string(path),
                constants.add_string(rest.npc_name),
                constants.add_string(rest.prompt),
                constants.add_string(rest.enough),
                constants.add_string(rest.not_enough),
                constants.add_string(rest.end),
                rest.price,
                rest.npc_id,
            )
        )

    shop_paths: set[str] = set()
    shop_item_count = 0
    for shop in sorted(
        shop_definitions, key=lambda value: value.source_path
    ):
        path = shop.source_path.replace(
            "\\", "/"
        ).strip("/").lower()
        if not path or path in shop_paths:
            raise ValueError(
                f"duplicate or empty PAL3 shop path: {path!r}"
            )
        if not 0 <= shop.shop_type <= 3:
            raise ValueError("PAL3 shop type is outside 0..3")
        if shop.bargaining not in (0, 1):
            raise ValueError(
                "PAL3 shop bargaining flag is not 0/1"
            )
        if not 0 <= shop.merchant_character <= 5:
            raise ValueError(
                "PAL3 shop merchant character is outside 0..5"
            )
        if not 0 <= shop.merchant_id <= 0xFFFFFFFF:
            raise ValueError(
                "PAL3 shop merchant ID is outside u32"
            )
        if not shop.item_ids:
            raise ValueError("PAL3 shop has no items")
        first_item = shop_item_count
        seen_items: set[int] = set()
        for item_id in shop.item_ids:
            if not 1 <= item_id <= 0xFFFFFFFF:
                raise ValueError(
                    "PAL3 shop item ID is outside u32"
                )
            if item_id in seen_items:
                raise ValueError(
                    f"duplicate PAL3 shop item ID {item_id}"
                )
            seen_items.add(item_id)
            shop_item_data.extend(SCRIPT_SHOP_ITEM.pack(item_id))
            shop_item_count += 1
        shop_paths.add(path)
        shop_data.extend(
            SCRIPT_SHOP.pack(
                constants.add_string(path),
                constants.add_string(shop.merchant_name),
                constants.add_string(shop.begin_talk),
                constants.add_string(shop.entry_buy),
                constants.add_string(shop.entry_sale),
                constants.add_string(shop.normal_accept),
                constants.add_string(shop.normal_cancel),
                constants.add_string(shop.no_money),
                constants.add_string(shop.leave),
                first_item,
                len(shop.item_ids),
                shop.merchant_id,
                shop.shop_type,
                shop.bargaining,
                shop.merchant_character,
                0,
            )
        )

    info = SCRIPT_INFO.pack(
        instruction_count,
        len(program.procedures),
        local_count,
        constants.count,
        len(constants.data),
        SCRIPT_INSTRUCTION.size,
        SCRIPT_PROCEDURE.size,
        0,
    )
    return build_pack(
        MAGIC_SCRIPT,
        [
            SectionPayload(
                SectionType.SCRIPT_INFO,
                info,
                count=1,
                stride=SCRIPT_INFO.size,
            ),
            SectionPayload(
                SectionType.SCRIPT_PROCEDURES,
                bytes(procedure_data),
                count=len(program.procedures),
                stride=SCRIPT_PROCEDURE.size,
            ),
            SectionPayload(
                SectionType.SCRIPT_CODE,
                bytes(instruction_data),
                count=instruction_count,
                stride=SCRIPT_INSTRUCTION.size,
            ),
            SectionPayload(
                SectionType.SCRIPT_LOCALS,
                bytes(local_data),
                count=local_count,
                stride=SCRIPT_LOCAL.size,
            ),
            SectionPayload(
                SectionType.SCRIPT_CONSTANTS,
                bytes(constants.data),
                count=len(constants.data),
                stride=1,
            ),
            SectionPayload(
                SectionType.SCRIPT_RESTS,
                bytes(rest_data),
                count=len(rest_paths),
                stride=SCRIPT_REST.size,
            ),
            SectionPayload(
                SectionType.SCRIPT_SHOPS,
                bytes(shop_data),
                count=len(shop_paths),
                stride=SCRIPT_SHOP.size,
            ),
            SectionPayload(
                SectionType.SCRIPT_SHOP_ITEMS,
                bytes(shop_item_data),
                count=shop_item_count,
                stride=SCRIPT_SHOP_ITEM.size,
            ),
        ],
        source_sha256,
    )
