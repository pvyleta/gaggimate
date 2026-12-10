"""The slot header layout has one source: fork/stm32/lib/boot/src/gm_slots_logic.h, which the bootloader on the board
reads. fork/scripts/build/gm_slot_header.py (which writes slot.bin and checks the images the module embeds) and
fork/scripts/bench/slots_read.py (which decodes the headers read over SWD) copy it. These tests read the C++ header and
fail when a copy differs from it, or when the Python writer stops producing the values the C++ host test expects.

    python -m unittest discover -s fork/scripts/build -p "test_slot_layout.py"
"""

import os
import re
import struct
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
HEADER = os.path.join(ROOT, "fork", "stm32", "lib", "boot", "src", "gm_slots_logic.h")
CPP_TEST = os.path.join(ROOT, "test", "fork", "test_slots_logic", "test_slots_logic.cpp")
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "fork", "scripts", "bench"))

import gm_slot_header as gm  # noqa: E402
import slots_read  # noqa: E402

# The names gm_slot_header.py must copy from the C++ header. A name dropped on either side fails the test, so a copy
# cannot quietly stop being checked.
SHARED = (
    "SLOT_BASE", "SLOT_SIZE", "SLOT_FIRST_SECTOR", "HEADER_BYTES", "HEADER_WORDS", "SRAM_FIRST", "SRAM_LIMIT",
    "BL_INFO_ADDRESS", "BL_INFO_MAGIC",
    "MAGIC", "LAYOUT", "ERASED", "CONFIRM_VALUE", "MD5_WORDS", "VERSION_BYTES", "MAX_BOOTS", "ACTIVATION_PAIRS",
    "H_MAGIC", "H_LAYOUT", "H_SEQ", "H_SIZE", "H_IMAGE_CRC", "H_MD5", "H_SLOT", "H_VERSION", "H_HEADER_CRC",
    "H_CONFIRMED", "H_REJECTED", "H_BOOTS", "H_ACTIVATIONS",
    "BOOT_CLEAN", "BOOT_FAILURE", "BOOT_BOOTLOADER_WATCHDOG", "REJECT_CRASHED", "REJECT_NEVER_CONFIRMED",
    "MODE_NONE", "MODE_ENTER_UPDATE", "MODE_IN_BOOTLOADER",
    "IMAGE_INFO_MAGIC", "IMAGE_INFO_VERSION",
)

STRUCT_CODES = {"uint32_t": "I", "uint8_t": "B", "char": "s"}


def _strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def _evaluate(expression, known):
    expression = re.sub(r"\b(0x[0-9A-Fa-f]+|\d+)[uUlL]+\b", r"\1", expression.strip())
    return eval(expression, {"__builtins__": {}}, dict(known))  # noqa: S307 - our own header, constants only


def parse_header(path=HEADER):
    """The constants of gm_slots_logic.h: scalars, arrays (as tuples) and enum members, by name."""
    with open(path, encoding="utf-8") as f:
        text = _strip_comments(f.read())
    known = {}
    for match in re.finditer(r"\benum\b[^{;]*\{([^}]*)\}", text):
        for item in match.group(1).split(","):
            if "=" in item:
                name, value = item.split("=", 1)
                known[name.strip()] = _evaluate(value, known)
    # The header is clang-formatted, so single spaces stand where they do; that keeps the pattern free of backtracking.
    pattern = r"\binline constexpr \w+ (\w+)(\[[^\]]*\])? = ([^;]+);"
    for match in re.finditer(pattern, text):
        name, is_array, value = match.groups()
        if is_array:
            known[name] = tuple(_evaluate(item, known) for item in value.strip().strip("{}").split(",") if item.strip())
        else:
            known[name] = _evaluate(value, known)
    return known, text


def image_info_format(text):
    """struct ImageInfo as a struct module format, field by field."""
    body = re.search(r"\bstruct ImageInfo \{([^}]*)\};", text).group(1)
    known, _ = parse_header()
    codes = []
    for field in body.split(";"):
        field = field.strip()
        if not field:
            continue
        match = re.fullmatch(r"(\w+)\s+\w+\s*(?:\[(\w+)\])?", field)
        if not match:
            raise ValueError("unexpected field in ImageInfo: %r" % field)
        kind, count = match.groups()
        size = known[count] if count in known else int(count) if count else None
        codes.append(("%d" % size if size else "") + STRUCT_CODES[kind])
    return "<" + "".join(codes)


class SlotLayoutParity(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cpp, cls.text = parse_header()

    def test_the_parser_reads_the_header(self):
        # A guard for the parser itself: values the header has held since layout 1.
        self.assertEqual(self.cpp["MAGIC"], 0x31534D47)
        self.assertEqual(self.cpp["SLOT_BASE"], (0x08004000, 0x08040000))
        self.assertEqual(self.cpp["BL_INFO_ADDRESS"], 0x08003FF0)
        self.assertEqual(self.cpp["H_ACTIVATIONS"], 48)

    def test_gm_slot_header_copies_every_shared_constant(self):
        for name in SHARED:
            with self.subTest(name=name):
                self.assertIn(name, self.cpp, "gm_slots_logic.h no longer has %s" % name)
                self.assertTrue(hasattr(gm, name), "gm_slot_header.py has no %s" % name)
                self.assertEqual(getattr(gm, name), self.cpp[name])

    def test_every_constant_with_a_cpp_name_matches(self):
        # A constant added to gm_slot_header.py under a name the header uses is checked too, without a list.
        for name in dir(gm):
            if name.isupper() and name in self.cpp:
                with self.subTest(name=name):
                    self.assertEqual(getattr(gm, name), self.cpp[name])

    def test_image_info_block(self):
        self.assertEqual(gm.IMAGE_INFO_FORMAT, image_info_format(self.text))
        self.assertEqual(struct.calcsize(gm.IMAGE_INFO_FORMAT), 80)
        self.assertIn("sizeof(ImageInfo) == %d" % gm.IMAGE_INFO_SIZE, self.text)

    def test_header_crc_covers_the_fixed_part(self):
        self.assertIn("crc32Words(header + H_LAYOUT, H_HEADER_CRC - H_LAYOUT)", self.text)

    def test_slots_read_uses_the_layout(self):
        self.assertEqual(slots_read.SLOT_BASE, self.cpp["SLOT_BASE"])
        self.assertEqual(slots_read.BL_INFO, self.cpp["BL_INFO_ADDRESS"])
        self.assertEqual((slots_read.MAGIC, slots_read.CONFIRM, slots_read.ERASED),
                         (self.cpp["MAGIC"], self.cpp["CONFIRM_VALUE"], self.cpp["ERASED"]))
        self.assertEqual(set(slots_read.BOOT), {self.cpp[n] for n in ("BOOT_CLEAN", "BOOT_FAILURE",
                                                                         "BOOT_BOOTLOADER_WATCHDOG")})
        self.assertEqual(set(slots_read.REJECT), {self.cpp["REJECT_CRASHED"], self.cpp["REJECT_NEVER_CONFIRMED"]})
        self.assertEqual(set(slots_read.MODE), {self.cpp[n] for n in ("MODE_NONE", "MODE_ENTER_UPDATE",
                                                                         "MODE_IN_BOOTLOADER")})
        self.assertEqual(slots_read.HEADER_READ_WORDS, self.cpp["H_ACTIVATIONS"] + 2 * self.cpp["ACTIVATION_PAIRS"])
        self.assertLessEqual(slots_read.HEADER_READ_WORDS, self.cpp["HEADER_WORDS"])


class SelfTest(unittest.TestCase):
    def test_selftest_passes(self):
        gm.selftest()

    def test_the_cpp_test_expects_the_same_values(self):
        # test_slots_logic.cpp checks the C++ side against these numbers; a change on one side only fails here.
        with open(CPP_TEST, encoding="utf-8") as f:
            text = f.read()
        for name, value in gm.SELFTEST_EXPECTED.items():
            if name.endswith(("size", "bytes")):
                continue
            with self.subTest(name=name):
                self.assertIn("0x%08Xu" % value, text)

    def test_table_crc_matches_the_bitwise_crc(self):
        def bitwise(crc, word):
            crc ^= word
            for _ in range(32):
                crc = ((crc << 1) ^ gm.CRC_POLYNOMIAL) if crc & 0x80000000 else (crc << 1)
                crc &= 0xFFFFFFFF
            return crc

        for word in range(0, 0x100000000, 0x01010101 * 7):
            self.assertEqual(gm.crc32_word(0xFFFFFFFF, word), bitwise(0xFFFFFFFF, word))


if __name__ == "__main__":
    unittest.main()
