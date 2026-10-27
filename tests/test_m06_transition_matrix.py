from __future__ import annotations

import sys
import unittest
from pathlib import Path


PROJECT_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PROJECT_ROOT / "tools" / "legacy_assets"))

from audit_m06_transition_matrix import CASES, SCENES, build_report  # noqa: E402


def sample(expected: dict[str, object]) -> list[str]:
    rotation = str(expected["rotation"])
    triggers = tuple(expected["triggers"])
    final_subscene = str(expected["final_subscene"])
    final_procedure = int(triggers[-1][1])
    scene = SCENES[final_subscene]
    lines = [
        "PAL3 FOR 9588 P3",
        "FRAMEBUFFER_ROTATE_180=1",
        f"AUTOTEST_ROTATION={rotation}",
        "AUTOTEST_PROC=0",
        "AUTOTEST_FOLLOWUP_PROC=0",
        "AUTOTEST_AUTO_CONFIRM=0",
        "AUTOTEST_GLOBAL_VALUE=21500",
        "AUTOTEST_SCENE=", "M06",
        "AUTOTEST_SUBSCENE=", str(expected["source_subscene"]),
        "AUTOTEST_PLAYER_RESULT=0",
    ]
    for count, (node, procedure) in enumerate(triggers, 1):
        lines.extend([
            f"TRIGGER_COUNT={count}",
            "TRIGGER_KIND=2",
            f"TRIGGER_INDEX={node}",
            f"TRIGGER_PROC={procedure}",
            f"SCE_PROC_START={procedure}",
            "SCE_START_RESULT=0",
            "SCE_SCENE_SWITCH_RESULT=0",
            "SCE_NOTE=", f"retail note {procedure}",
            f"SCE_PROC_COMPLETE={procedure}",
        ])
        if count == 1:
            lines.append("INPUT_RAW_KEYS=32" if rotation == "CW" else
                         "INPUT_PRESSED_ACTIONS=16")
        elif len(triggers) > 1:
            lines.append("INPUT_RAW_KEYS=1")
    lines.extend([
        "SCE_LOAD_SUBSCENE=", final_subscene,
        f"SCE_SCENE_TRIANGLES={scene['triangles']}",
        f"SCE_SCENE_NPCS={scene['npcs']}",
        f"SCE_SCENE_INITIALIZER={scene['initializer']}",
        "SCE_SCENE_SCRIPT_PROCEDURES=40",
        "SCE_SCENE_SCRIPT_INSTRUCTIONS=537",
        "AUTOTEST_GLOBAL_FINAL_VALUE=21500",
        "INPUT_TOUCH_DOWN=1",
        "MENU=OPEN",
        "MENU=EXIT",
        "MENU_EXIT_INPUT_RELEASED=1",
        f"FINAL_TRIGGER_COUNT={len(triggers)}",
        f"FINAL_TRIGGER_PROC={final_procedure}",
        "FINAL_SCE_STATE=0",
        f"FINAL_SCE_PROC={final_procedure}",
        "FINAL_SCE_OPCODE=2",
        f"FINAL_ROTATION={rotation}",
        "AUDIO_WRITE_ERRORS=0",
        "SHUTDOWN_MEM_CURRENT=0",
        "MEM_FAILED_ALLOCS=0",
        "MEM_INVALID_FREES=0",
    ])
    return lines


def samples() -> dict[str, list[str]]:
    return {name: sample(expected) for name, expected in CASES.items()}


class M06TransitionMatrixTests(unittest.TestCase):
    def report(self, overrides: dict[str, list[str]] | None = None):
        logs = samples()
        if overrides:
            logs.update(overrides)
        return build_report(logs)

    def test_all_original_transition_routes_pass(self) -> None:
        report = self.report()
        self.assertEqual(report["status"], "pass")
        self.assertEqual(report["procedure_coverage"], list(range(107, 119)))

    def test_direct_procedure_injection_is_rejected(self) -> None:
        lines = [
            "AUTOTEST_PROC=107" if line == "AUTOTEST_PROC=0" else line
            for line in samples()["p107"]
        ]
        case = self.report({"p107": lines})["cases"][0]
        self.assertEqual(case["status"], "fail")
        self.assertTrue(any("direct" in issue for issue in case["issues"]))

    def test_wrong_original_node_is_rejected(self) -> None:
        lines = [
            "TRIGGER_INDEX=9" if line == "TRIGGER_INDEX=3" else line
            for line in samples()["p109"]
        ]
        case = self.report({"p109": lines})["cases"][1]
        self.assertEqual(case["status"], "fail")
        self.assertTrue(any("node" in issue for issue in case["issues"]))

    def test_scene_change_cannot_reset_or_emit_proc_zero(self) -> None:
        lines = samples()["p111"] + ["TRIGGER_COUNT=1", "TRIGGER_PROC=0"]
        case = self.report({"p111": lines})["cases"][2]
        self.assertEqual(case["status"], "fail")
        self.assertTrue(any("procedure-0" in issue for issue in case["issues"]))

    def test_missing_paired_transition_is_rejected(self) -> None:
        lines = [
            line for line in samples()["p113"]
            if line not in ("TRIGGER_COUNT=2", "TRIGGER_INDEX=8",
                            "TRIGGER_PROC=118", "SCE_PROC_START=118",
                            "SCE_PROC_COMPLETE=118")
        ]
        self.assertEqual(
            self.report({"p113": lines})["cases"][3]["status"], "fail"
        )

    def test_wrong_final_scene_metrics_are_rejected(self) -> None:
        lines = [
            "SCE_SCENE_TRIANGLES=3715"
            if line == "SCE_SCENE_TRIANGLES=10502" else line
            for line in samples()["p114"]
        ]
        self.assertEqual(
            self.report({"p114": lines})["cases"][4]["status"], "fail"
        )

    def test_paired_route_requires_physical_direction(self) -> None:
        lines = [
            line for line in samples()["p116"] if line != "INPUT_RAW_KEYS=1"
        ]
        case = self.report({"p116": lines})["cases"][6]
        self.assertEqual(case["status"], "fail")
        self.assertTrue(any("direction" in issue for issue in case["issues"]))

    def test_ccw_input_and_clean_exit_are_required(self) -> None:
        lines = [
            line for line in samples()["p114"]
            if line not in ("INPUT_PRESSED_ACTIONS=16",
                            "MENU_EXIT_INPUT_RELEASED=1",
                            "SHUTDOWN_MEM_CURRENT=0")
        ]
        case = self.report({"p114": lines})["cases"][4]
        self.assertEqual(case["status"], "fail")
        self.assertGreaterEqual(len(case["issues"]), 3)

    def test_cancel_and_confirm_do_not_prove_direction_input(self) -> None:
        for key_mask in (0, 16, 32, 48, 64):
            with self.subTest(key_mask=key_mask):
                lines = [
                    f"INPUT_RAW_KEYS={key_mask}"
                    if line == "INPUT_RAW_KEYS=1" else line
                    for line in samples()["p116"]
                ]
                case = self.report({"p116": lines})["cases"][6]
                self.assertEqual(case["status"], "fail")
                self.assertTrue(any("direction" in issue for issue in case["issues"]))

    def test_all_physical_directions_and_confirm_combinations_are_accepted(self) -> None:
        for key_mask in (1, 2, 4, 8, 33, 34, 36, 40):
            with self.subTest(key_mask=key_mask):
                lines = [
                    f"INPUT_RAW_KEYS={key_mask}"
                    if line == "INPUT_RAW_KEYS=1" else line
                    for line in samples()["p116"]
                ]
                case = self.report({"p116": lines})["cases"][6]
                self.assertEqual(case["status"], "pass", case["issues"])

    def test_single_transition_does_not_require_direction_input(self) -> None:
        lines = samples()["p115"]
        self.assertNotIn("INPUT_RAW_KEYS=1", lines)
        case = self.report({"p115": lines})["cases"][5]
        self.assertEqual(case["status"], "pass", case["issues"])


if __name__ == "__main__":
    unittest.main()

