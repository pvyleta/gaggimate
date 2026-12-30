"""Host tests for check_upstream_stock.py. Run: python -m unittest discover -s fork/scripts/ci -p "test_check_upstream*.py" """

import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_upstream_stock as check  # noqa: E402


def lines(base_line, head_line):
    return lambda side, _address: ("a.cpp", base_line if side == "base" else head_line)


class InstructionTests(unittest.TestCase):
    def test_a_moved_line_number_is_explained(self):
        explained, problems = check.unexplained(["42000000:\tmovi\ta13, 111"], ["42000000:\tmovi\ta13, 120"], lines(109, 118))
        self.assertEqual((explained, problems), ([(0x42000000, 3)], []))

    def test_a_changed_value_is_not(self):
        # The same instruction with another constant, while its source line stayed or moved by a different amount.
        for source in (lines(20, 20), lines(20, 25)):
            _, problems = check.unexplained(["42000000:\tmovi.n\ta2, 20"], ["42000000:\tmovi.n\ta2, 10"], source)
            self.assertEqual(len(problems), 1)

    def test_a_constant_far_from_the_source_line_is_not(self):
        _, problems = check.unexplained(["42000000:\tmovi\ta2, 500"], ["42000000:\tmovi\ta2, 505"], lines(100, 105))
        self.assertEqual(len(problems), 1)

    def test_another_register_or_instruction_is_not(self):
        for new in ("42000000:\tmovi\ta3, 12", "42000000:\taddi\ta2, a2, 12"):
            _, problems = check.unexplained(["42000000:\tmovi\ta2, 10"], [new], lines(10, 12))
            self.assertEqual(len(problems), 1)

    def test_a_different_instruction_count_is_not(self):
        _, problems = check.unexplained(["42000000:\tret"], [], lines(1, 1))
        self.assertEqual(len(problems), 1)


class ByteTests(unittest.TestCase):
    def image(self, code, tail=0):
        header = bytes([0xE9, 1]) + bytes(22)
        segment = struct.pack("<II", 0x42000000, 512) + code.ljust(512, b"\0")
        return header + segment + bytes([tail]) * check.TRAILER_BYTES

    def test_only_the_instruction_and_the_trailer_may_differ(self):
        base, head = self.image(b"\x01\x02\x03"), self.image(b"\x01\x09\x03", tail=7)
        self.assertEqual(check.stray_bytes(base, head, [(0x42000000, 3)]), [])

    def test_changed_data_is_found(self):
        base, head = self.image(bytes(300)), self.image(bytes(299) + b"\x05")
        self.assertEqual(check.stray_bytes(base, head, [(0x42000000, 3)]), [24 + 8 + 299])


if __name__ == "__main__":
    unittest.main()
