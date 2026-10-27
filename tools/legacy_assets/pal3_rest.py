"""Validated PAL3 inn/rest script reader."""

from __future__ import annotations

from dataclasses import dataclass


@dataclass(frozen=True)
class RestDefinition:
    source_path: str
    npc_id: int
    npc_name: str
    price: int
    prompt: str
    enough: str
    not_enough: str
    end: str


_FIELD_NAMES = {
    "M_ID",
    "M_Name",
    "M_RestPrice",
    "M_Rest",
    "M_Enough",
    "M_NoEnough",
    "M_RestEnd",
}


def _normalize_path(value: str) -> str:
    return value.replace("\\", "/").strip("/").lower()


def parse_rest_definition(
    data: bytes,
    source_path: str,
) -> RestDefinition:
    if not source_path or "\0" in source_path:
        raise ValueError("PAL3 rest source path is invalid")
    text = data.decode("gbk")
    text = text.replace("\r\r\n", "\n")
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    fields: dict[str, str] = {}
    for source_line in text.splitlines():
        line = source_line.strip()
        if not line or line.startswith(";"):
            continue
        field_name = line.split(None, 1)[0]
        if field_name not in _FIELD_NAMES:
            continue
        dollar = line.find("$")
        ampersand = line.rfind("&")
        if dollar < 0 or ampersand <= dollar:
            raise ValueError(
                f"PAL3 rest field {field_name} is malformed"
            )
        if field_name in fields:
            raise ValueError(
                f"duplicate PAL3 rest field {field_name}"
            )
        fields[field_name] = line[dollar + 1 : ampersand]

    missing = sorted(_FIELD_NAMES - fields.keys())
    if missing:
        raise ValueError(
            "PAL3 rest definition is missing " + ", ".join(missing)
        )
    try:
        npc_id = int(fields["M_ID"], 10)
        price = int(fields["M_RestPrice"], 10)
    except ValueError as exc:
        raise ValueError(
            "PAL3 rest ID or price is not an integer"
        ) from exc
    if not 0 <= npc_id <= 0xFFFFFFFF:
        raise ValueError("PAL3 rest NPC ID is outside u32")
    if not 0 <= price <= 0x7FFFFFFF:
        raise ValueError("PAL3 rest price is outside s32")
    for field_name in (
        "M_Name",
        "M_Rest",
        "M_Enough",
        "M_NoEnough",
        "M_RestEnd",
    ):
        if not fields[field_name]:
            raise ValueError(
                f"PAL3 rest field {field_name} is empty"
            )
    return RestDefinition(
        source_path=_normalize_path(source_path),
        npc_id=npc_id,
        npc_name=fields["M_Name"],
        price=price,
        prompt=fields["M_Rest"],
        enough=fields["M_Enough"],
        not_enough=fields["M_NoEnough"],
        end=fields["M_RestEnd"],
    )
