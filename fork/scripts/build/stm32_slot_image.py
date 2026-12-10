"""Post-build step of env:controller-stm32-blackpill-a and -b (SQ-02, T-30, firmware-update.md 13.12).

After the link it writes $BUILD_DIR/slot.bin: the slot header (layout 1, sequence 1, confirmed) followed by firmware.bin, to
be written at the slot's address (fork/scripts/build/gm_slot_header.py). firmware.bin itself is the image the module embeds and sends.
With GM_SLOT_TRIAL=1 in the environment, slot.bin is left unconfirmed, so that the bench can watch the image confirm itself
after 60 s (firmware-update.md 13.5) or be rejected.

Uploading writes slot.bin at the slot's address over the ST-Link, verifies it, and erases the other slot's first sector, so
the image just flashed is the only valid one and the bootloader starts it. Only the ST-Link can do this: any other upload
protocol would write the image at the start of flash, over the bootloader, so the upload refuses it.
"""

import os
import sys
from os.path import join

Import("env")  # noqa: F821

sys.path.insert(0, join(env.subst("$PROJECT_DIR"), "fork", "scripts", "build"))  # noqa: F821
import gm_slot_header  # noqa: E402


def find_slot():
    for define in env.get("CPPDEFINES", []):  # noqa: F821
        if isinstance(define, (list, tuple)) and define[0] == "GM_STM32_SLOT":
            return int(define[1])
    sys.stderr.write("stm32_slot_image.py: -DGM_STM32_SLOT=0 or 1 is missing from build_flags\n")
    env.Exit(1)  # noqa: F821


SLOT = find_slot()
if SLOT not in (0, 1):
    sys.stderr.write("stm32_slot_image.py: GM_STM32_SLOT is %d, not 0 or 1\n" % SLOT)
    env.Exit(1)  # noqa: F821

FIRMWARE_BIN = join("$BUILD_DIR", "${PROGNAME}.bin")
SLOT_BIN = join("$BUILD_DIR", "slot.bin")


def write_slot_bin(target, source, env):
    with open(str(source[0]), "rb") as f:
        firmware = f.read()
    confirmed = os.environ.get("GM_SLOT_TRIAL", "") != "1"
    try:
        data, info = gm_slot_header.slot_image(firmware, SLOT, seq=1, confirmed=confirmed)
    except ValueError as error:
        sys.stderr.write("slot.bin: %s\n" % error)
        return 1
    with open(str(target[0]), "wb") as f:
        f.write(data)
    room = gm_slot_header.image_room(SLOT)
    print("slot.bin: slot %s, image %d B of %d B (%d %%), version '%s', %s" % (
        "AB"[SLOT], len(firmware), room, 100 * len(firmware) // room, info["version"],
        "confirmed" if confirmed else "on trial (GM_SLOT_TRIAL=1)"))
    return 0


slot_bin = env.Command(SLOT_BIN, FIRMWARE_BIN, env.VerboseAction(write_slot_bin, "Writing slot.bin"))  # noqa: F821
env.AlwaysBuild(slot_bin)  # noqa: F821  GM_SLOT_TRIAL can change between two runs while the image does not
env.Default(slot_bin)  # noqa: F821
env.Depends("upload", slot_bin)  # noqa: F821


def refuse_upload(target, source, env):
    sys.stderr.write("A slot build uploads only over the ST-Link (upload_protocol = stlink). Another protocol would write "
                     "it at 0x08000000, over the bootloader.\n")
    return 1


flags = list(env.get("UPLOADERFLAGS", []))  # noqa: F821
program = [i for i in range(len(flags) - 1) if flags[i] == "-c" and flags[i + 1].startswith("program ")]
if env.subst("$UPLOAD_PROTOCOL") != "stlink" or not program:  # noqa: F821
    env.AddPreAction("upload", refuse_upload)  # noqa: F821
else:
    path = env.subst(SLOT_BIN).replace("\\", "/")  # noqa: F821
    base = "0x%08X" % gm_slot_header.SLOT_BASE[SLOT]
    other = gm_slot_header.SLOT_FIRST_SECTOR[1 - SLOT]
    flags[program[-1] + 1] = (
        "init; reset halt; flash write_image erase {%s} %s bin; verify_image {%s} %s bin; "
        "flash erase_sector 0 %d %d; reset run; shutdown;" % (path, base, path, base, other, other))
    env.Replace(UPLOADERFLAGS=flags)  # noqa: F821
