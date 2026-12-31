"""slot.bin with a CPU that sleeps while it waits, for the simulator only:

    sleep_when_idle.py <slot.bin> <address of loop()> <address of PSM::cps()> <out>

The controller has nothing to do most of the time: FreeRTOS's idle task then calls the empty loop() without end, and at
start PSM::cps() counts the mains' zero crossings for a second with nothing but delay(0) in its loop. Renode would run
each of those instructions. Here loop() is WFI before its return, and that delay(0) is WFI too: the simulated CPU sleeps
until the next interrupt, and the virtual time in between costs nothing. Nothing else in the image changes but the
checksums the bootloader checks.
"""

import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "scripts", "build"))
import gm_slot_header as gm  # noqa: E402

WFI = b"\x30\xbf"
NOP = b"\x00\xbf"
RETURN = b"\x70\x47"  # bx lr
FILLERS = (b"\x00\x00", NOP)  # what the assembler puts after it, up to the next function
DELAY_0 = b"\x00\x20"  # movs r0, #0, then the four bytes of bl delay
CPS_BYTES = 80


def main():
    source, loop, cps, target = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3], 16), sys.argv[4]
    with open(source, "rb") as f:
        slot = f.read()
    image = bytearray(slot[gm.HEADER_BYTES:])
    base = gm.SLOT_BASE[0] + gm.HEADER_BYTES

    at = loop - base
    if image[at:at + 2] != RETURN or image[at + 2:at + 4] not in FILLERS:
        sys.exit(f"sleep_when_idle.py: loop() is not an empty function with room for WFI: {image[at:at + 4].hex()}")
    image[at:at + 4] = WFI + RETURN

    at = cps - base
    calls = [i for i in range(at, at + CPS_BYTES, 2)
             if image[i:i + 2] == DELAY_0 and image[i + 3] & 0xF8 == 0xF0 and image[i + 5] & 0xD0 == 0xD0]
    if len(calls) != 1:
        sys.exit(f"sleep_when_idle.py: {len(calls)} calls of delay(0) in PSM::cps(), not one: "
                 f"{image[at:at + CPS_BYTES].hex()}")
    image[calls[0]:calls[0] + 6] = WFI + NOP + NOP

    confirmed = struct.unpack_from("<I", slot, 4 * gm.H_CONFIRMED)[0] == gm.CONFIRM_VALUE
    with open(target, "wb") as f:
        f.write(gm.slot_image(bytes(image), 0, confirmed=confirmed)[0])


if __name__ == "__main__":
    main()
