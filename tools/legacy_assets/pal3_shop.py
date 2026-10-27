"""Validated PAL3 DealScript shop reader."""

from __future__ import annotations

from dataclasses import dataclass


@dataclass(frozen=True)
class ShopDefinition:
    source_path: str
    shop_type: int
    bargaining: int
    merchant_id: int
    merchant_name: str
    merchant_character: int
    begin_talk: str
    entry_buy: str
    entry_sale: str
    normal_accept: str
    normal_cancel: str
    no_money: str
    leave: str
    item_ids: tuple[int, ...]


_FIELD_NAMES = {
    "ST",
    "DK",
    "M_ID",
    "M_Name",
    "MC",
    "BeginTalk",
    "EntryBuy",
    "EntrySale",
    "NormalAcptTalk",
    "NormalCnslTalk",
    "NoEnoughMoney",
    "Leave",
}


def _normalize_path(value: str) -> str:
    return value.replace("\\", "/").strip("/").lower()


def parse_shop_definition(
    data: bytes,
    source_path: str,
) -> ShopDefinition:
    if not source_path or "\0" in source_path:
        raise ValueError("PAL3 shop source path is invalid")
    text = data.decode("gbk")
    text = text.replace("\r\r\n", "\n")
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    fields: dict[str, str] = {}
    item_ids: list[int] = []
    for source_line in text.splitlines():
        line = source_line.split(";", 1)[0].strip()
        if not line:
            continue
        field_name = line.split(None, 1)[0]
        if field_name not in _FIELD_NAMES and field_name != "Item_ID":
            continue
        dollar = line.find("$")
        ampersand = line.rfind("&")
        if dollar < 0 or ampersand <= dollar:
            raise ValueError(
                f"PAL3 shop field {field_name} is malformed"
            )
        value = line[dollar + 1 : ampersand]
        if field_name == "Item_ID":
            try:
                item_id = int(value, 10)
            except ValueError as exc:
                raise ValueError(
                    "PAL3 shop item ID is not an integer"
                ) from exc
            if not 1 <= item_id <= 0xFFFFFFFF:
                raise ValueError(
                    "PAL3 shop item ID is outside u32"
                )
            if item_id in item_ids:
                raise ValueError(
                    f"duplicate PAL3 shop item ID {item_id}"
                )
            item_ids.append(item_id)
            continue
        if field_name in fields:
            raise ValueError(
                f"duplicate PAL3 shop field {field_name}"
            )
        fields[field_name] = value

    missing = sorted(_FIELD_NAMES - fields.keys())
    if missing:
        raise ValueError(
            "PAL3 shop definition is missing " + ", ".join(missing)
        )
    if not item_ids:
        raise ValueError("PAL3 shop definition has no items")
    try:
        shop_type = int(fields["ST"], 10)
        bargaining = int(fields["DK"], 10)
        merchant_id = int(fields["M_ID"], 10)
        merchant_character = int(fields["MC"], 10)
    except ValueError as exc:
        raise ValueError(
            "PAL3 shop numeric field is not an integer"
        ) from exc
    if not 0 <= shop_type <= 3:
        raise ValueError("PAL3 shop type is outside 0..3")
    if bargaining not in (0, 1):
        raise ValueError("PAL3 shop bargaining flag is not 0/1")
    if not 0 <= merchant_id <= 0xFFFFFFFF:
        raise ValueError("PAL3 shop merchant ID is outside u32")
    if not 0 <= merchant_character <= 5:
        raise ValueError(
            "PAL3 shop merchant character is outside 0..5"
        )
    for field_name in _FIELD_NAMES - {
        "ST", "DK", "M_ID", "MC"
    }:
        if not fields[field_name]:
            raise ValueError(
                f"PAL3 shop field {field_name} is empty"
            )
    return ShopDefinition(
        source_path=_normalize_path(source_path),
        shop_type=shop_type,
        bargaining=bargaining,
        merchant_id=merchant_id,
        merchant_name=fields["M_Name"],
        merchant_character=merchant_character,
        begin_talk=fields["BeginTalk"],
        entry_buy=fields["EntryBuy"],
        entry_sale=fields["EntrySale"],
        normal_accept=fields["NormalAcptTalk"],
        normal_cancel=fields["NormalCnslTalk"],
        no_money=fields["NoEnoughMoney"],
        leave=fields["Leave"],
        item_ids=tuple(item_ids),
    )
