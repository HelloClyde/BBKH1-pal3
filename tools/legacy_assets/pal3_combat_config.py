"""Parse the PAL3 combat.ini formation data used by the original game."""

from __future__ import annotations

import configparser
import re
from dataclasses import dataclass
from decimal import Decimal, InvalidOperation, ROUND_HALF_UP


Q16_SCALE = Decimal(65536)
S32_MIN = -(1 << 31)
S32_MAX = (1 << 31) - 1
FORMATION_POSITION_COUNT = 6
ELEMENT_COUNT = 5
LEVEL_COUNT = 99
U32_MAX = (1 << 32) - 1
_SCENE_ELEMENT_LINE = re.compile(
    r"^([A-Za-z][A-Za-z0-9]*)\s+\$([1-5])&\s*$"
)
_UNSIGNED_DECIMAL = re.compile(r"^[0-9]+$")


@dataclass(frozen=True)
class CombatFormation:
    ally_positions_q16: tuple[tuple[int, int], ...]
    enemy_positions_q16: tuple[tuple[int, int], ...]
    ally_radius_q16: int
    ally_roll_q16: int
    enemy_radius_q16: int
    enemy_roll_q16: int

    def validate(self) -> None:
        for side, positions in (
            ("ally", self.ally_positions_q16),
            ("enemy", self.enemy_positions_q16),
        ):
            if len(positions) != FORMATION_POSITION_COUNT:
                raise ValueError(
                    f"{side} formation must have "
                    f"{FORMATION_POSITION_COUNT} positions"
                )
            for position in positions:
                if len(position) != 2:
                    raise ValueError(
                        f"{side} formation position must contain x/z"
                    )
                for value in position:
                    if not S32_MIN <= value <= S32_MAX:
                        raise ValueError(
                            f"{side} formation coordinate is out of s32"
                        )
        for side, radius in (
            ("ally", self.ally_radius_q16),
            ("enemy", self.enemy_radius_q16),
        ):
            if not 0 < radius <= S32_MAX:
                raise ValueError(
                    f"{side} formation radius must be positive"
                )
        for side, roll in (
            ("ally", self.ally_roll_q16),
            ("enemy", self.enemy_roll_q16),
        ):
            if not S32_MIN <= roll <= S32_MAX:
                raise ValueError(
                    f"{side} formation roll is out of s32"
                )


def _q16(value: str, field: str) -> int:
    try:
        number = Decimal(value.strip())
    except InvalidOperation as error:
        raise ValueError(
            f"combat.ini has invalid decimal {field}: {value!r}"
        ) from error
    if not number.is_finite():
        raise ValueError(
            f"combat.ini has non-finite decimal {field}: {value!r}"
        )
    scaled = int(
        (number * Q16_SCALE).to_integral_value(
            rounding=ROUND_HALF_UP
        )
    )
    if not S32_MIN <= scaled <= S32_MAX:
        raise ValueError(
            f"combat.ini q16 value is out of range for {field}"
        )
    return scaled


def _section(
    parser: configparser.ConfigParser, requested: str
) -> configparser.SectionProxy:
    for name in parser.sections():
        if name.casefold() == requested.casefold():
            return parser[name]
    raise ValueError(f"combat.ini is missing [{requested}]")


def _value(
    section: configparser.SectionProxy, key: str
) -> str:
    try:
        return section[key]
    except KeyError as error:
        raise ValueError(
            f"combat.ini is missing [{section.name}] {key}"
        ) from error


def _read_combat_ini(
    data: bytes,
) -> configparser.ConfigParser:
    try:
        text = data.decode("gbk")
    except UnicodeDecodeError as error:
        raise ValueError("combat.ini is not valid GBK text") from error
    parser = configparser.ConfigParser(
        interpolation=None,
        inline_comment_prefixes=(";", "#"),
        strict=True,
    )
    parser.optionxform = str.lower
    try:
        parser.read_string(text)
    except configparser.Error as error:
        raise ValueError(f"invalid combat.ini: {error}") from error
    return parser


def read_combat_formation(data: bytes) -> CombatFormation:
    parser = _read_combat_ini(data)

    role_positions = _section(parser, "RolePos")
    ally_lineup = _section(parser, "FiveLineup")
    enemy_lineup = _section(parser, "EnemyFiveLineup")

    def role_position(index: int) -> tuple[int, int]:
        return (
            _q16(
                _value(role_positions, f"role{index}-x"),
                f"Role{index}-x",
            ),
            _q16(
                _value(role_positions, f"role{index}-z"),
                f"Role{index}-z",
            ),
        )

    def center_position(
        section: configparser.SectionProxy,
    ) -> tuple[int, int]:
        return (
            _q16(_value(section, "x"), f"{section.name}.x"),
            _q16(_value(section, "z"), f"{section.name}.z"),
        )

    formation = CombatFormation(
        ally_positions_q16=(
            *(role_position(index) for index in range(5)),
            center_position(ally_lineup),
        ),
        enemy_positions_q16=(
            *(role_position(index) for index in range(5, 10)),
            center_position(enemy_lineup),
        ),
        ally_radius_q16=_q16(
            _value(ally_lineup, "radius"), "FiveLineup.radius"
        ),
        ally_roll_q16=_q16(
            _value(ally_lineup, "roll"), "FiveLineup.roll"
        ),
        enemy_radius_q16=_q16(
            _value(enemy_lineup, "radius"),
            "EnemyFiveLineup.radius",
        ),
        enemy_roll_q16=_q16(
            _value(enemy_lineup, "roll"),
            "EnemyFiveLineup.roll",
        ),
    )
    formation.validate()
    return formation


def read_combat_level_experience(data: bytes) -> tuple[int, ...]:
    """Read cumulative experience thresholds for PAL3 levels 1..99."""
    parser = _read_combat_ini(data)
    level_section = _section(parser, "Level")
    expected_keys = {str(level) for level in range(1, LEVEL_COUNT + 1)}
    actual_keys = set(level_section.keys())
    if actual_keys != expected_keys:
        missing = sorted(expected_keys - actual_keys, key=int)
        extra = sorted(actual_keys - expected_keys)
        if missing:
            raise ValueError(
                "combat.ini [Level] is missing level "
                + ", ".join(missing)
            )
        raise ValueError(
            "combat.ini [Level] has unexpected key "
            + ", ".join(extra)
        )
    thresholds: list[int] = []
    for level in range(1, LEVEL_COUNT + 1):
        raw_value = level_section[str(level)].strip()
        if not _UNSIGNED_DECIMAL.fullmatch(raw_value):
            raise ValueError(
                f"combat.ini [Level] {level} is not an unsigned integer"
            )
        value = int(raw_value, 10)
        if value > U32_MAX:
            raise ValueError(
                f"combat.ini [Level] {level} exceeds u32"
            )
        if level == 1:
            if value != 0:
                raise ValueError(
                    "combat.ini [Level] level 1 must start at zero"
                )
        elif value <= thresholds[-1]:
            raise ValueError(
                "combat.ini [Level] thresholds must be strictly "
                "increasing"
            )
        thresholds.append(value)
    return tuple(thresholds)


def read_combat_scene_elements(data: bytes) -> dict[str, int]:
    """Read the battle-scene five-element table from combatscn.txt.

    The licensed file stores 1-based element values in the order
    water/fire/wind/thunder/earth.  Runtime values are zero-based.
    """
    try:
        text = data.decode("gbk")
    except UnicodeDecodeError as error:
        raise ValueError(
            "combatscn.txt is not valid GBK text"
        ) from error
    elements: dict[str, int] = {}
    in_table = False
    finished = False
    for line_number, source_line in enumerate(
        text.splitlines(), start=1
    ):
        line = source_line.split("//", 1)[0]
        line = line.split(";", 1)[0].strip()
        if not line:
            continue
        if not in_table:
            if line.casefold() == "begin,fivemagic":
                in_table = True
            continue
        if line.casefold() == "end":
            finished = True
            break
        match = _SCENE_ELEMENT_LINE.fullmatch(line)
        if not match:
            raise ValueError(
                "combatscn.txt has invalid fivemagic line "
                f"{line_number}: {source_line!r}"
            )
        scene_name = match.group(1).casefold()
        if scene_name in elements:
            raise ValueError(
                "combatscn.txt has duplicate battle scene "
                f"{scene_name}"
            )
        element = int(match.group(2)) - 1
        if element < 0 or element >= ELEMENT_COUNT:
            raise ValueError(
                "combatscn.txt battle element is out of range"
            )
        elements[scene_name] = element
    if not in_table:
        raise ValueError(
            "combatscn.txt is missing BEGIN,fivemagic"
        )
    if not finished:
        raise ValueError(
            "combatscn.txt fivemagic table is missing END"
        )
    if not elements:
        raise ValueError(
            "combatscn.txt fivemagic table is empty"
        )
    return elements
