"""Deterministic SCE opcode coverage reports for the 9588 runtime."""

from __future__ import annotations

import json
from collections import defaultdict
from pathlib import Path

from pal3_sce import OPCODES, SceProgram


# These sets describe semantic support in src/sce_vm.c.  A placeholder is
# deliberately not counted as implemented even when it lets a procedure
# continue, because the original visual behavior is still missing.
VM_IMPLEMENTED_OPCODES = frozenset(
    {
        1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19,
        20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30,
        32, 33, 34, 35, 36, 37, 38, 39, 41, 42, 43,
        46, 47, 48, 49, 50, 51, 52, 53, 54, 62, 63, 65, 66, 67, 68, 69, 70,
        71, 72, 81, 91,
        76, 77, 78, 79, 85, 87, 88, 89, 90,
        74, 80, 82, 83, 86, 100, 101, 103, 104, 105, 106, 107, 108, 109, 110, 112, 113, 115, 116,
        117, 118, 119, 124, 128, 130,
        120, 121, 122, 123, 126, 127,
        131, 132, 133, 134, 135, 136, 102, 111, 125, 137, 138, 140, 141,
        142, 143, 144, 145, 146, 147, 148, 149, 150, 152, 153, 154, 155, 156, 157, 158, 159, 201,
        202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 214, 221,
        250, 251,
    }
)
VM_PLACEHOLDER_OPCODES = frozenset()


def opcode_support(opcode: int) -> str:
    if opcode in VM_IMPLEMENTED_OPCODES:
        return "implemented"
    if opcode in VM_PLACEHOLDER_OPCODES:
        return "placeholder"
    return "unsupported"


def build_coverage_report(
    program: SceProgram,
    *,
    source_name: str,
    source_sha256: str,
) -> dict[str, object]:
    occurrences: dict[int, list[tuple[int, int]]] = defaultdict(list)
    procedures: list[dict[str, object]] = []
    instruction_count = 0

    for procedure in program.procedures:
        procedure_opcodes = {
            instruction.opcode
            for instruction in procedure.instructions
        }
        unsupported = sorted(
            opcode
            for opcode in procedure_opcodes
            if opcode_support(opcode) == "unsupported"
        )
        placeholders = sorted(
            opcode
            for opcode in procedure_opcodes
            if opcode_support(opcode) == "placeholder"
        )
        if unsupported:
            status = "unsupported"
        elif placeholders:
            status = "placeholder"
        else:
            status = "implemented"
        procedures.append(
            {
                "procedure_id": procedure.source.proc_id,
                "name": procedure.source.name,
                "instruction_count": len(procedure.instructions),
                "status": status,
                "unsupported_opcodes": unsupported,
                "placeholder_opcodes": placeholders,
            }
        )
        for instruction in procedure.instructions:
            occurrences[instruction.opcode].append(
                (procedure.source.proc_id, instruction.pc)
            )
            instruction_count += 1

    status_instruction_counts = {
        "implemented": 0,
        "placeholder": 0,
        "unsupported": 0,
    }
    opcode_rows: list[dict[str, object]] = []
    for opcode in sorted(occurrences):
        hits = occurrences[opcode]
        status = opcode_support(opcode)
        status_instruction_counts[status] += len(hits)
        opcode_rows.append(
            {
                "opcode": opcode,
                "name": OPCODES[opcode].name,
                "status": status,
                "instruction_count": len(hits),
                "procedure_ids": sorted({proc_id for proc_id, _ in hits}),
                "first_occurrence": {
                    "procedure_id": hits[0][0],
                    "source_pc": hits[0][1],
                },
            }
        )

    status_opcode_counts = {
        status: sum(
            row["status"] == status for row in opcode_rows
        )
        for status in (
            "implemented",
            "placeholder",
            "unsupported",
        )
    }
    return {
        "schema_version": 1,
        "source": {
            "name": source_name,
            "sha256": source_sha256.lower(),
        },
        "summary": {
            "procedure_count": len(program.procedures),
            "instruction_count": instruction_count,
            "opcode_count": len(opcode_rows),
            "instruction_status_counts": status_instruction_counts,
            "opcode_status_counts": status_opcode_counts,
        },
        "opcodes": opcode_rows,
        "procedures": procedures,
    }


def write_coverage_report(
    path: Path,
    report: dict[str, object],
) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(
        json.dumps(
            report,
            ensure_ascii=False,
            indent=2,
            sort_keys=True,
        )
        + "\n",
        encoding="utf-8",
    )
    temporary.replace(path)
