from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/legacy_assets"))
from install_emulator_save import validate_save_size


class SaveSizeTests(unittest.TestCase):
    def test_legacy_and_h1_formats(self):
        for size in (2184, 5312, 5600, 5704, 5792, 23304, 23328, 41936):
            with self.subTest(size=size):
                validate_save_size(size)

    def test_partial_h1_extension(self):
        for size in (5793, 9952, 14548, 23303, 23305, 23327, 23329, 41423, 41425):
            with self.subTest(size=size), self.assertRaises(ValueError):
                validate_save_size(size)
