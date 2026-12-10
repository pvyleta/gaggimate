#!/usr/bin/env python3
"""Says whether the stock controller differs from upstream's only by log line numbers (fork/docs/runbooks/upstream-merge.md section 5.4).

The lines the fork adds to upstream's files move the __LINE__ that log calls carry, so compare_images.sh reports a
difference even when the fork leaks nothing into the stock build. This checks that nothing else differs:

- every differing instruction loads a constant into the same register, and the constant moved by exactly as many lines
  as the source line the instruction comes from;
- every differing byte of firmware.bin belongs to such an instruction, to the ELF hash or to the trailing checksum.

    GM_COMPARE_DIR=<dir> bash fork/scripts/ci/compare_images.sh upstream/master controller
    python fork/scripts/ci/check_upstream_stock.py <dir>/out

Exit status: 0 only line numbers differ, 1 something else differs, 2 the check could not be made.
"""

import glob
import os
import re
import struct
import subprocess
import sys

LOAD = re.compile(r"^ *([0-9a-f]{8}):\s+(movi(?:\.n)?)\s+(a\d+), (-?\w+)\s*$")
ELF_HASH = range(0xB0, 0xD0)  # esp_app_desc_t.app_elf_sha256, behind the image and segment headers
TRAILER_BYTES = 33  # the image's checksum byte and SHA-256
LINE_SLACK = 3  # a log call spread over several lines carries a later line than the instruction maps to


def unexplained(base, head, source_line):
    """Returns (explained, problems). `base`, `head`: disassembly lines. `source_line(side, address)`: (file, line)."""
    if len(base) != len(head):
        return [], [f"instruction count differs: {len(base)} and {len(head)}"]
    explained, problems = [], []
    for old, new in zip(base, head):
        if old == new:
            continue
        a, b = LOAD.match(old), LOAD.match(new)
        if not a or not b or a.group(1, 2, 3) != b.group(1, 2, 3):
            problems.append(f"{old.strip()} -> {new.strip()}: not the same constant load")
            continue
        address = int(a.group(1), 16)
        old_value, new_value = int(a.group(4), 0), int(b.group(4), 0)
        (old_file, old_line), (new_file, new_line) = source_line("base", address), source_line("head", address)
        same_move = new_value - old_value == new_line - old_line != 0
        if os.path.basename(old_file) != os.path.basename(new_file) or not same_move \
                or not 0 <= old_value - old_line <= LINE_SLACK:
            problems.append(f"{a.group(1)}: constant {old_value} -> {new_value}, source line {old_line} -> {new_line}")
            continue
        explained.append((address, 2 if a.group(2).endswith(".n") else 3))
    return explained, problems


def file_offsets(image, instructions):
    """The offsets in an ESP image of the bytes of each (address, size) instruction."""
    segments, offset = [], 24
    for _ in range(image[1]):
        load, size = struct.unpack_from("<II", image, offset)
        segments.append((load, size, offset + 8))
        offset += 8 + size
    out = set()
    for address, length in instructions:
        for load, size, data in segments:
            if load <= address < load + size:
                out.update(range(data + address - load, data + address - load + length))
                break
        else:
            raise ValueError(f"0x{address:08x} is in no segment of the image")
    return out


def stray_bytes(base, head, instructions):
    """Offsets that differ although no explained instruction, hash or checksum accounts for them."""
    allowed = file_offsets(base, instructions) | set(ELF_HASH) | set(range(len(base) - TRAILER_BYTES, len(base)))
    return [i for i, (a, b) in enumerate(zip(base, head)) if a != b and i not in allowed]


def tool(name):
    found = glob.glob(os.path.expanduser(f"~/.platformio/packages/toolchain-xtensa-esp32s3/bin/*-{name}*"))
    if not found:
        raise OSError(f"no {name} in PlatformIO's Xtensa toolchain: build the stock controller first")
    return found[0]


def run(*command):
    return subprocess.run(command, capture_output=True, text=True, check=True).stdout


def main(out):
    sides = {s: os.path.join(out, s, "controller") for s in ("base", "head")}
    listing, images = {}, {}
    for side, folder in sides.items():
        text = run(tool("objdump"), "-d", "--no-show-raw-insn", os.path.join(folder, "firmware.elf"))
        listing[side] = [line for line in text.splitlines() if re.match(r"^ *[0-9a-f]{8}:", line)]
        with open(os.path.join(folder, "firmware.bin"), "rb") as f:
            images[side] = f.read()

    def source_line(side, address):
        text = run(tool("addr2line"), "-e", os.path.join(sides[side], "firmware.elf"), f"0x{address:08x}").strip()
        path, line = re.sub(r" \(discriminator.*", "", text).rsplit(":", 1)
        return path, int(line) if line.isdigit() else 0

    explained, problems = unexplained(listing["base"], listing["head"], source_line)
    if len(images["base"]) != len(images["head"]):
        problems.append("firmware.bin differs in size")
    elif not problems:
        stray = stray_bytes(images["base"], images["head"], explained)
        if stray:
            problems.append(f"{len(stray)} differing bytes outside those instructions, first at 0x{stray[0]:X}")
    for problem in problems:
        print(problem)
    print(f"{len(explained)} log line numbers differ, {len(problems)} other differences")
    return 1 if problems else 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(2)
    try:
        sys.exit(main(sys.argv[1]))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"check_upstream_stock: {error}", file=sys.stderr)
        sys.exit(2)
