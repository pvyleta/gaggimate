#!/usr/bin/env python3
"""Compares the images that fork/scripts/ci/compare_images.sh built: <base-dir>/<env>/*.bin against <head-dir>/<env>/*.bin.

An ESP32 application image carries the SHA-256 of its ELF file. The ELF file holds debug information, which changes when
source lines move although the code does not. Two images that differ only in that field, and in the checksum and digest
that follow from it, count as identical, and the report says so. Every other byte has to match.

Exit status: 0 every image is identical, 1 at least one differs or exists on one side only, 2 there was nothing to compare.
"""

import hashlib
import os
import struct
import sys

ESP_IMAGE_MAGIC = 0xE9
APP_DESC_OFFSET = 32  # esp_image_header_t (24 bytes), then the first segment's header (8 bytes)
APP_DESC_MAGIC = 0xABCD5432
ELF_SHA_OFFSET = APP_DESC_OFFSET + 144  # esp_app_desc_t.app_elf_sha256
HASH_APPENDED_OFFSET = 23  # esp_image_header_t.hash_appended


def without_elf_hash(data):
    """The image with the fields that follow from its ELF file zeroed, or None if it is not an ESP32 application image."""
    if len(data) < ELF_SHA_OFFSET + 32 or data[0] != ESP_IMAGE_MAGIC:
        return None
    if struct.unpack_from("<I", data, APP_DESC_OFFSET)[0] != APP_DESC_MAGIC:
        return None
    out = bytearray(data)
    out[ELF_SHA_OFFSET : ELF_SHA_OFFSET + 32] = bytes(32)
    tail = 33 if data[HASH_APPENDED_OFFSET] == 1 else 1  # the checksum byte, then the SHA-256 if the header says so
    out[-tail:] = bytes(tail)
    return bytes(out)


def read(path):
    if not os.path.isfile(path):
        return None
    with open(path, "rb") as f:
        return f.read()


def first_difference(base, head):
    for offset, (a, b) in enumerate(zip(base, head)):
        if a != b:
            return offset
    return min(len(base), len(head))


def compare(base, head):
    """(identical, what to report)"""
    if base is None or head is None:
        return False, "only in the %s" % ("head" if base is None else "base")
    if base == head:
        return True, "identical, sha256 %s" % hashlib.sha256(head).hexdigest()[:16]
    if len(base) != len(head):
        return False, "DIFFERS: %+d bytes, first difference at 0x%X" % (len(head) - len(base), first_difference(base, head))
    masked = without_elf_hash(base)
    if masked is not None and masked == without_elf_hash(head):
        return True, "identical apart from the ELF file's SHA-256 and what follows from it"
    count = sum(a != b for a, b in zip(base, head))
    return False, "DIFFERS: %d bytes, first difference at 0x%X" % (count, first_difference(base, head))


def images(side):
    found = set()
    for env in os.listdir(side):
        folder = os.path.join(side, env)
        if os.path.isdir(folder):
            found.update((env, name) for name in os.listdir(folder) if name.endswith(".bin"))
    return found


def main(argv):
    if len(argv) != 3:
        print("usage: image_diff.py <base-dir> <head-dir>", file=sys.stderr)
        return 2
    base_dir, head_dir = argv[1], argv[2]
    names = sorted(images(base_dir) | images(head_dir))
    if not names:
        print("image_diff: no images found", file=sys.stderr)
        return 2

    rows = ["| env | image | bytes (base) | bytes (head) | result |", "|---|---|---|---|---|"]
    different = 0
    for env, name in names:
        base = read(os.path.join(base_dir, env, name))
        head = read(os.path.join(head_dir, env, name))
        identical, result = compare(base, head)
        different += not identical
        rows.append(
            "| %s | %s | %s | %s | %s |"
            % (env, name, "-" if base is None else len(base), "-" if head is None else len(head), result)
        )
    verdict = "All %d images are identical." % len(names) if not different else "%d of %d images differ." % (different, len(names))
    report = "\n".join(rows) + "\n\n" + verdict + "\n"
    print(report, end="")
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write("## Image comparison\n\n" + report)
    return 1 if different else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
