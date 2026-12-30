"""Merge the module's build into one image for its first install over USB, written at offset 0.

A module that runs Gaggiuino, or nothing, has no GaggiMate bootloader, partition table or OTA data, so the app image that
the fork's releases carry for the update over Wi-Fi is not enough for a first install. This script lays out what
`pio run -e display-headless-n16r8 -t upload` writes, in one file:

    0x0      bootloader.bin   the ESP32-S3's second-stage bootloader, from the env's build folder
    0x8000   partitions.bin   the partition table, from the env's build folder
    otadata  boot_app0.bin    OTA data that boots the first app slot (docs/boot_app0.bin, Arduino's file)
    ota_0    firmware.bin     the app, the same file as the release's display-headless-n16r8-firmware.bin

The offsets of otadata and the first app slot are read from the partition table, not assumed. Gaps are 0xFF, as erased
flash reads. The gap between the partition table and otadata holds the NVS partition, so writing this file erases the
module's settings. The file ends with the app: the rest of the flash (LittleFS and the second app slot) is left as it was,
and the firmware formats LittleFS when it cannot mount it. The browser flasher on the install guide's site writes this
file (fork/site/, releasing.md section 8.1).

    python fork/scripts/build/merge_module_image.py .pio/build/display-headless-n16r8 -o factory.bin
"""

import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.realpath(os.path.join(HERE, "..", "..", ".."))
BOOT_APP0 = os.path.join(ROOT, "docs", "boot_app0.bin")

BOOTLOADER_OFFSET = 0x0  # the ESP32-S3's ROM loads the second stage from here (the ESP32 uses 0x1000)
PARTITIONS_OFFSET = 0x8000
ENTRY_BYTES = 32
ENTRY_MAGIC = 0x50AA  # little-endian 0xAA 0x50
TYPE_APP = 0x00
TYPE_DATA = 0x01
SUBTYPE_OTA_0 = 0x10
SUBTYPE_OTADATA = 0x00
APP_MAGIC = 0xE9  # first byte of an ESP32 image, bootloader and app alike


def parse_partitions(table):
    """Return (type, subtype, offset, size, label) for each entry, up to the end marker or the MD5 entry."""
    entries = []
    for pos in range(0, len(table) - ENTRY_BYTES + 1, ENTRY_BYTES):
        magic, ptype, subtype, offset, size = struct.unpack_from("<HBBII", table, pos)
        if magic != ENTRY_MAGIC:
            break
        label = table[pos + 12:pos + 28].split(b"\0", 1)[0].decode("ascii", "replace")
        entries.append((ptype, subtype, offset, size, label))
    return entries


def find(entries, ptype, subtype):
    for e in entries:
        if e[0] == ptype and e[1] == subtype:
            return e
    return None


def merge(bootloader, partitions, boot_app0, app):
    """Return (image, layout): the merged image and (offset, size, name) for each part. Raises ValueError when a part does not fit or is not what it should be."""
    if not bootloader or bootloader[0] != APP_MAGIC:
        raise ValueError("bootloader.bin is not an ESP32 image (first byte is not 0xe9)")
    if not app or app[0] != APP_MAGIC:
        raise ValueError("firmware.bin is not an ESP32 app image (first byte is not 0xe9)")
    entries = parse_partitions(partitions)
    if not entries:
        raise ValueError("partitions.bin holds no partition entries")
    otadata = find(entries, TYPE_DATA, SUBTYPE_OTADATA)
    ota_0 = find(entries, TYPE_APP, SUBTYPE_OTA_0)
    if otadata is None or ota_0 is None:
        raise ValueError("the partition table has no otadata or no ota_0 partition")
    if len(boot_app0) > otadata[3]:
        raise ValueError("boot_app0.bin (%d bytes) is larger than otadata (%d bytes)" % (len(boot_app0), otadata[3]))
    if len(app) > ota_0[3]:
        raise ValueError("firmware.bin (%d bytes) is larger than ota_0 (%d bytes)" % (len(app), ota_0[3]))

    parts = sorted([
        (BOOTLOADER_OFFSET, bootloader, "bootloader.bin"),
        (PARTITIONS_OFFSET, partitions, "partitions.bin"),
        (otadata[2], boot_app0, "boot_app0.bin"),
        (ota_0[2], app, "firmware.bin"),
    ])
    out = bytearray()
    for offset, data, name in parts:
        if offset < len(out):
            raise ValueError("%s at 0x%x overlaps the part before it (which ends at 0x%x)" % (name, offset, len(out)))
        out += b"\xff" * (offset - len(out))
        out += data
    return bytes(out), [(offset, len(data), name) for offset, data, name in parts]


def in_checkout(path):
    """Return the path resolved, if it lies inside this checkout. The script reads build output and writes release
    staging files there; release_fork.sh refuses a --build-dir outside the checkout for the same reason."""
    resolved = os.path.realpath(path)
    if os.path.commonpath([resolved, ROOT]) != ROOT:
        raise ValueError("%s is outside the checkout %s" % (path, ROOT))
    return resolved


def read(path):
    # in_checkout() is the path check; Sonar's taint analysis does not see commonpath() as one (pythonsecurity:S8707).
    with open(in_checkout(path), "rb") as f:  # NOSONAR
        return f.read()


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("build_dir", help="the env's build folder, e.g. .pio/build/display-headless-n16r8")
    ap.add_argument("-o", "--output", required=True, help="the merged image to write")
    ap.add_argument("--app", help="the app image (default: firmware.bin in the build folder)")
    ap.add_argument("--boot-app0", default=BOOT_APP0, help="the OTA data image (default: docs/boot_app0.bin)")
    args = ap.parse_args(argv)

    try:
        image, layout = merge(
            read(os.path.join(args.build_dir, "bootloader.bin")),
            read(os.path.join(args.build_dir, "partitions.bin")),
            read(args.boot_app0),
            read(args.app or os.path.join(args.build_dir, "firmware.bin")),
        )
        output = in_checkout(args.output)  # the path check, as in read()
        with open(output, "wb") as f:  # NOSONAR
            f.write(image)
    except (OSError, ValueError) as e:
        print("merge_module_image.py: %s" % e, file=sys.stderr)
        return 1
    for offset, size, name in layout:
        print("0x%06x  %8d B  %s" % (offset, size, name))
    print("%s: %d bytes" % (args.output, len(image)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
