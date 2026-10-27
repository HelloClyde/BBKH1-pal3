"""PAL3 SCE bytecode decoder.

The original bytecode is converted on the host.  The 9588 runtime never
needs to parse this variable-width representation.
"""

from __future__ import annotations

import struct
from collections import Counter
from dataclasses import dataclass
from typing import TypeAlias

from pal3_formats import SceFile, SceProcedure


OperandScalar: TypeAlias = int | float | str


@dataclass(frozen=True)
class SceListItem:
    tag: int
    text: str


SceOperand: TypeAlias = OperandScalar | tuple[SceListItem, ...]


@dataclass(frozen=True)
class SceOpcodeSpec:
    name: str
    operand_types: tuple[str, ...]


@dataclass(frozen=True)
class SceInstruction:
    procedure_id: int
    pc: int
    opcode: int
    access: int
    name: str
    operands: tuple[SceOperand, ...]
    size: int


@dataclass(frozen=True)
class SceDecodedProcedure:
    source: SceProcedure
    instructions: tuple[SceInstruction, ...]


@dataclass(frozen=True)
class SceProgram:
    source: SceFile
    procedures: tuple[SceDecodedProcedure, ...]

    def opcode_counts(self) -> Counter[int]:
        return Counter(
            instruction.opcode
            for procedure in self.procedures
            for instruction in procedure.instructions
        )


def _spec(name: str, *operand_types: str) -> SceOpcodeSpec:
    return SceOpcodeSpec(name, tuple(operand_types))


OPCODES = {
    1: _spec("Idle", "f32"),
    2: _spec("ScriptRunMode", "i32"),
    3: _spec("Goto", "u32"),
    5: _spec("FOP", "i32"),
    6: _spec("GT", "i16", "i32"),
    7: _spec("LS", "i16", "i32"),
    8: _spec("EQ", "i16", "i32"),
    9: _spec("NEQ", "i16", "i32"),
    10: _spec("GEQ", "i16", "i32"),
    11: _spec("LEQ", "i16", "i32"),
    12: _spec("TestGoto", "u32"),
    13: _spec("Let", "i16", "i32"),
    14: _spec("Add", "i16", "i32"),
    16: _spec("Call", "u32"),
    17: _spec("Rnd", "i16", "i32"),
    19: _spec("Between", "i16", "i32", "i32"),
    20: _spec("RolePathTo", "i32", "i32", "i32", "i32"),
    21: _spec("RoleSetPos", "i32", "i32", "i32"),
    22: _spec("RoleShowAction", "i32", "string", "i32"),
    23: _spec("RoleSetFace", "i32", "i32"),
    24: _spec("RoleTurnFace", "i32", "i32"),
    25: _spec("TeamOpen"),
    26: _spec("TeamClose"),
    27: _spec("RoleInput", "i32"),
    28: _spec("RoleActive", "i32", "i32"),
    29: _spec("RoleScript", "i32", "i32"),
    30: _spec("CameraFocusRole", "i32"),
    31: _spec("CameraFocusPoint", "f32", "f32", "f32"),
    32: _spec("CameraPush", "f32", "f32", "i32"),
    33: _spec("CameraRotate", "f32", "f32", "f32", "i32"),
    34: _spec(
        "CameraMove", "f32", "f32", "f32", "f32", "i32"
    ),
    35: _spec("CameraWag", "f32", "f32", "f32", "i32"),
    36: _spec(
        "CameraSet", "f32", "f32", "f32", "f32", "f32", "f32"
    ),
    37: _spec("CameraDefault", "i32"),
    38: _spec("CameraPushState"),
    39: _spec("CameraPopState"),
    41: _spec("SetRoleAtt", "i32", "i32", "i32"),
    42: _spec("LK_Ghost", "i32"),
    43: _spec("FavorAdd", "i32", "i32"),
    46: _spec("AddItem", "i32", "i32"),
    47: _spec("RemoveItem", "i32"),
    48: _spec("AddMoney", "i32"),
    49: _spec("GetMoney", "i16"),
    50: _spec("GetFavor", "i16", "i32"),
    51: _spec("AddSkill", "i32", "i32"),
    52: _spec("GetFavorite", "i16"),
    # The sole retail occurrence is Q16/124.  Unlike the neighboring query
    # opcodes, the destination variable is the final logical operand.
    53: _spec("GetRoleAtt", "i32", "i32", "i16"),
    54: _spec("FullRoleAtt", "i32", "i32"),
    62: _spec("Dlg", "string"),
    63: _spec("LoadScene", "string", "string"),
    65: _spec("DlgSel", "list"),
    66: _spec("GetDlgSel", "i16"),
    67: _spec("DlgFace", "i32", "string", "i32"),
    68: _spec("Note", "string"),
    69: _spec("FadeOut"),
    70: _spec("FadeIn"),
    71: _spec("RoleStop", "i32"),
    72: _spec("RoleEmote", "i32", "i32"),
    74: _spec("Climb", "i32", "i32"),
    76: _spec("DlgTime", "string"),
    77: _spec("GetTimeSel", "i16"),
    78: _spec("HaveItem", "i32"),
    79: _spec("PlaySound", "string", "i32"),
    80: _spec(
        "CombatBoss", "i32", "i32", "i32", "i32", "i32", "i32"
    ),
    81: _spec("FadeOutWhite"),
    82: _spec("CombatMaxRound", "i32"),
    83: _spec("CombatMustFail"),
    85: _spec("ObjectActive", "i32", "i32"),
    86: _spec("Caption", "string", "i32"),
    87: _spec("OpenDoor", "i32"),
    88: _spec("HY_Mode", "i32"),
    89: _spec("HY_FLY", "f32", "f32", "f32"),
    90: _spec(
        "ObjectMove", "i32", "f32", "f32", "f32", "f32"
    ),
    91: _spec("FadeInWhite"),
    100: _spec("Deal", "string"),
    101: _spec("GetHSLv", "i16"),
    102: _spec("SwitchRS", "i32"),
    103: _spec("HS_Entry", "i32"),
    104: _spec("APPREntry"),
    105: _spec("KillFlyerEntry"),
    106: _spec("ENCAMP_Entry", "i32"),
    107: _spec("SKEE_Entry", "i32"),
    108: _spec("GetAppr", "i16"),
    109: _spec("Enable_Sword", "i32"),
    110: _spec("Enable_JusticeBook", "i32"),
    111: _spec("Specify_Compos", "i32"),
    112: _spec("CaveGameEntry"),
    113: _spec("Start_HideFight"),
    115: _spec("Movie", "string"),
    116: _spec("SetRoleTexture", "i32", "string"),
    117: _spec("Rotate", "i32", "i32", "i32"),
    118: _spec("Quake", "f32", "f32"),
    119: _spec("ShowChatRest", "string", "u32", "u32", "u32"),
    120: _spec("GetHS_ManageType", "i16"),
    121: _spec("GetHS_Period_type", "i16"),
    122: _spec("GetHS_Accrual_type", "i16"),
    123: _spec("GetHS_UnHock_type", "i16"),
    124: _spec("Trigger", "i32"),
    125: _spec("SetBigMapElement", "i32", "i32"),
    126: _spec("GetSwitch", "string", "i32", "i16"),
    127: _spec("EntryRow", "i32", "i32"),
    128: _spec("RotateInv", "i32", "i32", "i32"),
    130: _spec("Dist", "i16", "i16"),
    131: _spec("CombatNotGameOver"),
    132: _spec("GetCombat", "i16"),
    133: _spec("Music", "string", "i32"),
    134: _spec("StopMusic"),
    135: _spec("RoleFadeOut", "i32"),
    136: _spec("RoleFadeIn", "i32"),
    137: _spec("IfInTeam", "i32"),
    138: _spec("Enable_SwordSkill", "i32"),
    140: _spec("Snow", "i32"),
    141: _spec("ScrEft", "i32"),
    142: _spec("CEft_Pos", "f32", "f32", "f32"),
    143: _spec("CEft", "i32"),
    144: _spec("CEft_Role", "i32"),
    145: _spec("AverageLv", "i32", "i32"),
    146: _spec("EntrySmeltSys", "u32"),
    147: _spec("Switch2Menu"),
    148: _spec("CEft_Load", "i32"),
    149: _spec("GiveCloth", "i16"),
    150: _spec("LoadAct", "i32", "string"),
    152: _spec("WaterMagic", "i32"),
    153: _spec("FullTeamAtt"),
    154: _spec("NavigationBeeFlyTo", "i32", "i32", "i32"),
    155: _spec("CameraYaw", "f32"),
    156: _spec("XJ_Pic"),
    157: _spec("PawnshopNote", "string"),
    158: _spec("ObjNotLoad", "i32"),
    159: _spec("InitFlower"),
    201: _spec("RolePathOut", "i32", "i32", "i32", "i32"),
    202: _spec("InTeam", "i32", "i32"),
    203: _spec("RoleSetLayer", "i32", "i32"),
    204: _spec("RoleCtrl", "i32"),
    205: _spec("RoleOverlap", "i32", "i32"),
    206: _spec("RoleScale", "i32", "f32"),
    207: _spec("RoleActAutoStand", "i32", "i32"),
    208: _spec("RoleMoveBack", "i32", "f32"),
    209: _spec("RoleFaceRole", "i32", "i32"),
    210: _spec("RoleTurnFaceA", "i32", "i32"),
    211: _spec("TeamOpenA"),
    212: _spec("TeamCloseA"),
    214: _spec("RoleMoveTo", "i32", "i32", "i32", "i32"),
    221: _spec("RoleEndAction", "i32"),
    250: _spec("CameraFree", "i32"),
    251: _spec("CameraFocusObject", "i32"),
}


class _CodeReader:
    def __init__(self, data: bytes, procedure_id: int) -> None:
        self.data = data
        self.procedure_id = procedure_id
        self.position = 0

    def read(self, size: int) -> bytes:
        if size < 0 or self.position + size > len(self.data):
            raise ValueError(
                f"Truncated SCE instruction in procedure "
                f"{self.procedure_id} at pc {self.position}"
            )
        result = self.data[self.position : self.position + size]
        self.position += size
        return result

    def unpack(self, fmt: str):
        size = struct.calcsize("<" + fmt)
        return struct.unpack("<" + fmt, self.read(size))

    def i16(self) -> int:
        return self.unpack("h")[0]

    def u16(self) -> int:
        return self.unpack("H")[0]

    def i32(self) -> int:
        return self.unpack("i")[0]

    def u32(self) -> int:
        return self.unpack("I")[0]

    def f32(self) -> float:
        return self.unpack("f")[0]


def _read_string(reader: _CodeReader) -> str:
    size = reader.u16()
    if size == 0:
        raise ValueError(
            f"Zero-length SCE string in procedure "
            f"{reader.procedure_id} at pc {reader.position - 2}"
        )
    raw = reader.read(size)
    if raw[-1] != 0:
        raise ValueError(
            f"Unterminated SCE string in procedure "
            f"{reader.procedure_id} at pc {reader.position - size}"
        )
    try:
        return raw[:-1].decode("gbk")
    except UnicodeDecodeError as error:
        raise ValueError(
            f"Invalid GBK SCE string in procedure "
            f"{reader.procedure_id} at pc {reader.position - size}"
        ) from error


def _read_operand(reader: _CodeReader, operand_type: str) -> SceOperand:
    if operand_type == "i16":
        return reader.i16()
    if operand_type == "i32":
        return reader.i32()
    if operand_type == "u32":
        return reader.u32()
    if operand_type == "f32":
        return reader.f32()
    if operand_type == "string":
        return _read_string(reader)
    if operand_type == "list":
        count = reader.u16()
        if count > 0x4000:
            raise ValueError(
                f"Implausible SCE list count {count} in procedure "
                f"{reader.procedure_id}"
            )
        items = []
        for _ in range(count):
            tag = reader.read(1)[0]
            if tag != 3:
                raise ValueError(
                    f"Unsupported SCE dialogue-list item type {tag} "
                    f"in procedure {reader.procedure_id}"
                )
            items.append(SceListItem(tag, _read_string(reader)))
        return tuple(reversed(items))
    raise AssertionError(f"Unsupported SCE operand type: {operand_type}")


def decode_procedure(
    procedure: SceProcedure, *, compact: bool = False
) -> SceDecodedProcedure:
    reader = _CodeReader(procedure.code, procedure.proc_id)
    instructions: list[SceInstruction] = []
    while reader.position < len(procedure.code):
        pc = reader.position
        opcode = reader.u16()
        access = reader.u16()
        spec = OPCODES.get(opcode)
        if spec is None:
            raise ValueError(
                f"Unknown SCE opcode {opcode} in procedure "
                f"{procedure.proc_id} at pc {pc}"
            )
        operand_types = spec.operand_types
        if opcode == 10 and access == 3:
            operand_types = ("i16", "i16")
        # The licensed hockshop/invesths.sce predates the scene-module
        # bytecode layout as well as using compact procedure headers.  In
        # this variant an empty DlgFace portrait is omitted completely,
        # access-0 comparisons store both values as 32-bit integers, and
        # SwitchRS stores its small render-state value as a 16-bit integer.
        # These byte boundaries are required to decode the following retail
        # dialogue and branch targets; applying them only to a file whose
        # compact header was observed keeps the main SCE dialect strict.
        if compact and opcode in range(6, 12) and access == 0:
            operand_types = ("i32", "i32")
        if compact and opcode == 102 and access == 1:
            operand_types = ("i16",)
        # T01/T02 retain a retail legacy copy of ShowChatRest whose bytecode
        # predates the three callback operands.  It contains only the config
        # string.  A plausible, terminated string at the current position is
        # unambiguous here: normal PAL3 records start with a procedure id
        # (roughly 1000+), which cannot fit in the remaining instruction bytes.
        if compact and opcode == 67:
            side = reader.i32()
            role_id = reader.i32()
            operands = (role_id, "", side)
        elif opcode == 119:
            saved_position = reader.position
            legacy_path: str | None = None
            if saved_position + 2 <= len(reader.data):
                candidate_size = struct.unpack_from(
                    "<H", reader.data, saved_position
                )[0]
                candidate_end = saved_position + 2 + candidate_size
                if (
                    candidate_size > 0
                    and candidate_end <= len(reader.data)
                    and reader.data[candidate_end - 1] == 0
                ):
                    try:
                        legacy_path = reader.data[
                            saved_position + 2 : candidate_end - 1
                        ].decode("gbk")
                    except UnicodeDecodeError:
                        legacy_path = None
            if legacy_path is not None:
                reader.position = candidate_end
                operands = (legacy_path, 0, 0, 0)
            else:
                operands_reversed = tuple(
                    _read_operand(reader, operand_type)
                    for operand_type in reversed(operand_types)
                )
                operands = tuple(reversed(operands_reversed))
        else:
            operands_reversed = tuple(
                _read_operand(reader, operand_type)
                for operand_type in reversed(operand_types)
            )
            operands = tuple(reversed(operands_reversed))
        instructions.append(
            SceInstruction(
                procedure_id=procedure.proc_id,
                pc=pc,
                opcode=opcode,
                access=access,
                name=spec.name,
                operands=operands,
                size=reader.position - pc,
            )
        )

    branch_targets = {
        instruction.pc for instruction in instructions
    } | {len(procedure.code)}
    for instruction in instructions:
        if instruction.opcode not in (3, 12):
            continue
        target = instruction.operands[0]
        assert isinstance(target, int)
        if target not in branch_targets:
            raise ValueError(
                f"SCE {instruction.name} in procedure "
                f"{procedure.proc_id} at pc {instruction.pc} targets "
                f"non-instruction offset {target}"
            )
    return SceDecodedProcedure(procedure, tuple(instructions))


def decode_sce(source: SceFile) -> SceProgram:
    return SceProgram(
        source,
        tuple(
            decode_procedure(procedure, compact=source.compact)
            for procedure in source.procedures
        ),
    )
