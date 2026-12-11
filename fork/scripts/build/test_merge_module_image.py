"""The merged first-install image of the module (merge_module_image.py) puts each part where the partition table says.

    python -m unittest discover -s fork/scripts/build -p "test_merge_module_image.py"
"""

import os
import struct
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import merge_module_image as mm  # noqa: E402


def entry(ptype, subtype, offset, size, label):
    return struct.pack("<HBBII16sI", mm.ENTRY_MAGIC, ptype, subtype, offset, size, label.encode(), 0)


# Arduino-ESP32's default_16MB.csv, which the module's board (LilyGo-T-RGB.json) names.
DEFAULT_16MB = (
    entry(0x01, 0x02, 0x9000, 0x5000, "nvs")
    + entry(0x01, 0x00, 0xE000, 0x2000, "otadata")
    + entry(0x00, 0x10, 0x10000, 0x640000, "app0")
    + entry(0x00, 0x11, 0x650000, 0x640000, "app1")
    + entry(0x01, 0x82, 0xC90000, 0x360000, "spiffs")
    + entry(0x01, 0x03, 0xFF0000, 0x10000, "coredump")
    + b"\xff" * 32
)
BOOTLOADER = b"\xe9" + b"\x01" * 0x4FFF
BOOT_APP0 = b"\x00" * 32 + b"\xff" * (0x2000 - 32)
APP = b"\xe9" + b"\x02" * 0x1000


class MergeTest(unittest.TestCase):
    def test_layout(self):
        image, layout = mm.merge(BOOTLOADER, DEFAULT_16MB, BOOT_APP0, APP)
        self.assertEqual([o for o, _, _ in layout], [0x0, 0x8000, 0xE000, 0x10000])
        self.assertEqual(image[0:len(BOOTLOADER)], BOOTLOADER)
        self.assertEqual(image[0x8000:0x8000 + len(DEFAULT_16MB)], DEFAULT_16MB)
        self.assertEqual(image[0xE000:0x10000], BOOT_APP0)
        self.assertEqual(image[0x10000:], APP)
        self.assertEqual(set(image[len(BOOTLOADER):0x8000]), {0xFF})

    def test_reads_offsets_from_the_table(self):
        table = entry(0x01, 0x00, 0xD000, 0x2000, "otadata") + entry(0x00, 0x10, 0x20000, 0x100000, "app0")
        image, layout = mm.merge(BOOTLOADER, table, BOOT_APP0, APP)
        self.assertEqual([o for o, _, _ in layout], [0x0, 0x8000, 0xD000, 0x20000])
        self.assertEqual(image[0x20000:], APP)

    def test_refuses_bad_parts(self):
        with self.assertRaises(ValueError):
            mm.merge(b"\x00" * 16, DEFAULT_16MB, BOOT_APP0, APP)  # not an image
        with self.assertRaises(ValueError):
            mm.merge(BOOTLOADER, DEFAULT_16MB, BOOT_APP0, b"\x00" + APP)  # not an app
        with self.assertRaises(ValueError):
            mm.merge(BOOTLOADER, b"\xff" * 64, BOOT_APP0, APP)  # no table
        with self.assertRaises(ValueError):
            mm.merge(BOOTLOADER, entry(0x00, 0x10, 0x10000, 0x640000, "app0"), BOOT_APP0, APP)  # no otadata
        with self.assertRaises(ValueError):
            mm.merge(b"\xe9" * 0x9000, DEFAULT_16MB, BOOT_APP0, APP)  # bootloader runs into the table
        small = entry(0x01, 0x00, 0xE000, 0x2000, "otadata") + entry(0x00, 0x10, 0x10000, 0x100, "app0")
        with self.assertRaises(ValueError):
            mm.merge(BOOTLOADER, small, BOOT_APP0, APP)  # app larger than its slot

    def test_paths_outside_the_checkout_are_refused(self):
        with self.assertRaises(ValueError):
            mm.in_checkout(os.path.join(mm.ROOT, "..", "elsewhere.bin"))
        self.assertEqual(mm.in_checkout(os.path.join(mm.ROOT, "docs", "boot_app0.bin")), os.path.realpath(mm.BOOT_APP0))
        self.assertEqual(mm.main([os.path.join(mm.ROOT, ".."), "-o", os.path.join(mm.ROOT, "x.bin")]), 1)

    def test_boot_app0_in_repo_fits(self):
        with open(mm.BOOT_APP0, "rb") as f:
            self.assertLessEqual(len(f.read()), 0x2000)


if __name__ == "__main__":
    unittest.main()
