"""SQ-02 (firmware-update.md): the slot header (layout 1) and the image info block in Python.

fork/stm32/lib/boot/src/gm_slots_logic.h is the one source of the layout: the bootloader on the board reads it, and it never
changes (a new layout takes a new LAYOUT value). The constants below copy it, and fork/scripts/build/test_slot_layout.py,
run in CI, fails when a copy here or in fork/scripts/bench/slots_read.py differs from the header. `--selftest` checks the
CRC and the header of a fixed image against the values that test/fork/test_slots_logic checks on the C++ side.

Used by fork/scripts/build/stm32_slot_image.py (the PlatformIO post-build step of the slot envs) to write slot.bin: the header followed
by the image, confirmed, sequence number 1, for the ST-Link. By hand:

    python fork/scripts/build/gm_slot_header.py .pio/build/controller-stm32-blackpill-a/firmware.bin --slot 0 -o slot.bin
    python fork/scripts/build/gm_slot_header.py --selftest
"""

import argparse
import hashlib
import struct
import sys

SLOT_BASE = (0x08004000, 0x08040000)
SLOT_SIZE = (0x3C000, 0x40000)
SLOT_FIRST_SECTOR = (1, 6)
HEADER_BYTES = 512
HEADER_WORDS = HEADER_BYTES // 4
SRAM_FIRST = 0x20000000
SRAM_LIMIT = 0x20020000

BL_INFO_ADDRESS = 0x08003FF0
BL_INFO_MAGIC = 0x4C424D47  # "GMBL"

MAGIC = 0x31534D47  # "GMS1"
LAYOUT = 1
ERASED = 0xFFFFFFFF
CONFIRM_VALUE = 0x464E4F43  # "CONF"
MD5_WORDS = 4
VERSION_BYTES = 64
MAX_BOOTS = 10
ACTIVATION_PAIRS = 8

# Word indices into the header (HeaderWord).
H_MAGIC = 0
H_LAYOUT = 1
H_SEQ = 2
H_SIZE = 3
H_IMAGE_CRC = 4
H_MD5 = 5
H_SLOT = 9
H_VERSION = 10
H_HEADER_CRC = 26
H_CONFIRMED = 32
H_REJECTED = 33
H_BOOTS = 34
H_ACTIVATIONS = 48

# The values of the boot words (BootCause) and of the rejected word (RejectReason).
BOOT_CLEAN = 1
BOOT_FAILURE = 2
BOOT_BOOTLOADER_WATCHDOG = 3
REJECT_CRASHED = 1
REJECT_NEVER_CONFIRMED = 2

# BKP17R, the bootloader's mode word.
MODE_NONE = 0
MODE_ENTER_UPDATE = 0x54445055  # "UPDT"
MODE_IN_BOOTLOADER = 0x4E524C42  # "BLRN"

IMAGE_INFO_MAGIC = 0x49494D47  # "GMII"
IMAGE_INFO_VERSION = 1
# struct ImageInfo: magic, magicCheck, infoVersion, slot, layout, reserved0, reserved1, version[VERSION_BYTES].
IMAGE_INFO_FORMAT = "<IIBBBBI%ds" % VERSION_BYTES
IMAGE_INFO_SIZE = struct.calcsize(IMAGE_INFO_FORMAT)

CRC_POLYNOMIAL = 0x04C11DB7


def image_room(slot):
    return SLOT_SIZE[slot] - HEADER_BYTES


def _crc_table():
    table = []
    for byte in range(256):
        crc = byte << 24
        for _ in range(8):
            crc = ((crc << 1) ^ CRC_POLYNOMIAL) if crc & 0x80000000 else (crc << 1)
        table.append(crc & 0xFFFFFFFF)
    return tuple(table)


_CRC_TABLE = _crc_table()


def crc32_word(crc, word):
    """One word through the STM32 CRC unit: polynomial 0x04C11DB7, from bit 31, no reflection (a byte at a time)."""
    crc ^= word
    for _ in range(4):
        crc = ((crc << 8) & 0xFFFFFFFF) ^ _CRC_TABLE[crc >> 24]
    return crc


def crc32_words(words, crc=0xFFFFFFFF):
    for word in words:
        crc = crc32_word(crc, word)
    return crc


def crc32_image(image):
    """Little-endian words over the image, the last one padded with 0xFF (erased flash)."""
    padded = image + b"\xff" * (-len(image) % 4)
    return crc32_words(struct.unpack("<%dI" % (len(padded) // 4), padded))


def find_image_info(image):
    for offset in range(0, len(image) - IMAGE_INFO_SIZE + 1, 16):
        magic, check = struct.unpack_from("<II", image, offset)
        if magic == IMAGE_INFO_MAGIC and check == (~IMAGE_INFO_MAGIC & 0xFFFFFFFF):
            return offset
    return -1


def parse_image_info(image, offset):
    _, _, info_version, slot, layout, _, _, raw = struct.unpack_from(IMAGE_INFO_FORMAT, image, offset)
    version = raw.split(b"\0", 1)[0].decode("ascii", "replace")
    return {"info_version": info_version, "slot": slot, "layout": layout, "version": version}


def md5_words(image):
    """The image's MD5 as four little-endian words. MD5 is a checksum here, as in the J1 update's BEGIN, not security."""
    return struct.unpack("<4I", hashlib.md5(image, usedforsecurity=False).digest())


def build_header(seq, image, slot, version, confirmed):
    words = [ERASED] * HEADER_WORDS
    words[H_LAYOUT] = LAYOUT
    words[H_SEQ] = seq
    words[H_SIZE] = len(image)
    words[H_IMAGE_CRC] = crc32_image(image)
    words[H_MD5 : H_MD5 + MD5_WORDS] = md5_words(image)
    words[H_SLOT] = slot
    text = version.encode("ascii")[: VERSION_BYTES - 1].ljust(VERSION_BYTES, b"\0")
    words[H_VERSION : H_VERSION + VERSION_BYTES // 4] = struct.unpack("<16I", text)
    words[H_HEADER_CRC] = crc32_words(words[H_LAYOUT:H_HEADER_CRC])
    words[H_MAGIC] = MAGIC
    if confirmed:
        words[H_CONFIRMED] = CONFIRM_VALUE
    return struct.pack("<%dI" % HEADER_WORDS, *words), words


def slot_image(firmware, slot, seq=1, confirmed=True):
    """The header and the image, ready to write at SLOT_BASE[slot]. Raises ValueError if the image does not fit the slot."""
    offset = find_image_info(firmware)
    if offset < 0:
        raise ValueError("no image info block: is this a slot build (GM_STM32_SLOTS)?")
    info = parse_image_info(firmware, offset)
    if info["slot"] != slot:
        raise ValueError("image linked for slot %d, not slot %d" % (info["slot"], slot))
    if info["layout"] > LAYOUT:
        raise ValueError("image writes header layout %d, newer than %d" % (info["layout"], LAYOUT))
    if not 0 < len(firmware) <= image_room(slot):
        raise ValueError("image of %d B does not fit slot %d (%d B)" % (len(firmware), slot, image_room(slot)))
    # The vector table: initial stack pointer in SRAM, reset handler inside this slot (Thumb bit set).
    sp, reset = struct.unpack_from("<II", firmware, 0)
    start = SLOT_BASE[slot] + HEADER_BYTES
    if not (SRAM_FIRST < sp <= SRAM_LIMIT) or not (reset & 1) or not (start <= (reset & ~1) < start + len(firmware)):
        raise ValueError("vector table does not fit slot %d (sp 0x%08x, reset 0x%08x)" % (slot, sp, reset))
    header, _ = build_header(seq, firmware, slot, info["version"], confirmed)
    return header + firmware, info


# The fixed image's values, which test/fork/test_slots_logic expects from the C++ side too.
SELFTEST_EXPECTED = {
    "crc32(0x12345678)": 0xDF8A8A2B,
    "fixed image size": 1027,
    "fixed image crc": 0x5068B0E4,
    "fixed image md5 w0": 0xAB13FA43,
    "fixed header crc": 0x773629F4,
    "fixed header bytes": HEADER_BYTES,
}


def selftest():
    """Check the CRC and a fixed image's header; raises AssertionError on a mismatch, returns the values."""

    # CRC-32/MPEG-2, bit by bit: the unit's word order is the MPEG-2 CRC over each word's bytes from the most significant.
    def mpeg2(data):
        crc = 0xFFFFFFFF
        for byte in data:
            crc ^= byte << 24
            for _ in range(8):
                crc = ((crc << 1) ^ CRC_POLYNOMIAL) if crc & 0x80000000 else (crc << 1)
                crc &= 0xFFFFFFFF
        return crc

    if mpeg2(b"123456789") != 0x0376E6E7:
        raise AssertionError("the bitwise CRC-32/MPEG-2 misses its check value")
    for word in (0x00000000, 0x12345678, 0xFFFFFFFF, 0x80000001, 0xA5A5A5A5):
        if crc32_word(0xFFFFFFFF, word) != mpeg2(word.to_bytes(4, "big")):
            raise AssertionError("the table CRC differs from the bitwise one for 0x%08X" % word)
    image = bytes(range(256)) * 4 + b"\x01\x02\x03"
    header, words = build_header(7, image, 1, "v1.2.3-test", confirmed=False)
    values = {
        "crc32(0x12345678)": crc32_word(0xFFFFFFFF, 0x12345678),
        "fixed image size": len(image),
        "fixed image crc": words[H_IMAGE_CRC],
        "fixed image md5 w0": words[H_MD5],
        "fixed header crc": words[H_HEADER_CRC],
        "fixed header bytes": len(header),
    }
    wrong = ["%s is 0x%08X, not 0x%08X" % (name, values[name], value)
             for name, value in SELFTEST_EXPECTED.items() if values[name] != value]
    if wrong:
        raise AssertionError("; ".join(wrong))
    return values


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("firmware", nargs="?", help="firmware.bin of a slot build")
    parser.add_argument("--slot", type=int, choices=(0, 1))
    parser.add_argument("--seq", type=int, default=1)
    parser.add_argument("-o", "--output")
    parser.add_argument("--selftest", action="store_true")
    args = parser.parse_args()
    if args.selftest:
        try:
            values = selftest()
        except AssertionError as error:
            sys.stderr.write("gm_slot_header: selftest failed: %s\n" % error)
            return 1
        for name, value in values.items():
            print("%-20s = %s" % (name, value if name.endswith(("size", "bytes")) else "0x%08X" % value))
        return 0
    if not (args.firmware and args.slot is not None and args.output):
        parser.error("firmware, --slot and -o are needed")
    try:
        with open(args.firmware, "rb") as f:
            firmware = f.read()
        data, info = slot_image(firmware, args.slot, args.seq)
    except (OSError, ValueError) as error:
        sys.stderr.write("gm_slot_header: %s\n" % error)
        return 1
    with open(args.output, "wb") as f:
        f.write(data)
    print("slot %s: %d B image, version '%s', wrote %s" % ("AB"[args.slot], len(firmware), info["version"], args.output))
    return 0


if __name__ == "__main__":
    sys.exit(main())
