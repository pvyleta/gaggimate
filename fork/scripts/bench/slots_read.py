"""Read the BlackPill's slot state over SWD without halting the core (SQ-02, firmware-update.md 3, 4.1 and 5.2).

Prints the bootloader's info words, both slot headers (fixed part and flag words) and BKP17R to BKP19R, decoded. Needs the
ST-Link and OpenOCD from PlatformIO; no other OpenOCD session or upload may run at the same time.

The layout comes from fork/scripts/build/gm_slot_header.py, which fork/scripts/build/test_slot_layout.py holds to the
bootloader's header in CI.

Usage: python fork/scripts/bench/slots_read.py
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build"))
import gm_slot_header as gm  # noqa: E402

OCD = os.path.join(os.path.expanduser("~"), ".platformio", "packages", "tool-openocd")
SLOT_BASE = gm.SLOT_BASE
BL_INFO = gm.BL_INFO_ADDRESS
BKP17R = 0x40002894  # RTC base + 0x94; BKP18R and BKP19R follow
MAGIC, CONFIRM, ERASED = gm.MAGIC, gm.CONFIRM_VALUE, gm.ERASED
BOOT = {gm.BOOT_CLEAN: "clean", gm.BOOT_FAILURE: "failure", gm.BOOT_BOOTLOADER_WATCHDOG: "bootloader watchdog"}
REJECT = {gm.REJECT_CRASHED: "crashed", gm.REJECT_NEVER_CONFIRMED: "never confirmed"}
MODE = {gm.MODE_NONE: "empty", gm.MODE_ENTER_UPDATE: "UPDT (enter update)", gm.MODE_IN_BOOTLOADER: "BLRN (in bootloader)"}
# The header words read: the fixed part and the flag words, up to the last activation pair.
HEADER_READ_WORDS = gm.H_ACTIVATIONS + 2 * gm.ACTIVATION_PAIRS
RCC_FLAGS = ((31, "lpwr"), (30, "wwdg"), (29, "iwdg"), (28, "software"), (27, "por"), (26, "pin"), (25, "bor"))


def read_words():
    cmds = ["init"]
    for base, count in ((SLOT_BASE[0], HEADER_READ_WORDS), (SLOT_BASE[1], HEADER_READ_WORDS), (BL_INFO, 4), (BKP17R, 3)):
        cmds.append(f"echo \"MEM 0x{base:08x} [read_memory 0x{base:08x} 32 {count}]\"")
    cmds.append("shutdown")
    args = [os.path.join(OCD, "bin", "openocd.exe"), "-s", os.path.join(OCD, "openocd", "scripts"), "-f",
            "interface/stlink.cfg", "-c", "transport select swd", "-f", "target/stm32f4x.cfg", "-c", "; ".join(cmds)]
    out = subprocess.run(args, capture_output=True, text=True)
    words = {}
    for line in (out.stdout + out.stderr).splitlines():
        m = re.match(r"^MEM 0x([0-9a-f]{8}) (.*)$", line.strip())
        if m:
            addr = int(m.group(1), 16)
            for i, w in enumerate(m.group(2).split()):
                words[addr + 4 * i] = int(w, 16)
    if not words:
        sys.exit("no memory read; OpenOCD said:\n" + out.stderr[-1500:])
    return words


def text(words, base, first, count):
    raw = b"".join(words[base + 4 * (first + i)].to_bytes(4, "little") for i in range(count))
    return raw.split(b"\0", 1)[0].decode("ascii", "replace")


def slot(words, n):
    base = SLOT_BASE[n]
    w = [words[base + 4 * i] for i in range(HEADER_READ_WORDS)]
    name = "AB"[n]
    if w[gm.H_MAGIC] == ERASED and w[gm.H_LAYOUT] == ERASED:
        return f"slot {name}: erased header"
    magic = "GMS1" if w[gm.H_MAGIC] == MAGIC else f"magic 0x{w[gm.H_MAGIC]:08x} (not valid)"
    md5 = "".join(x.to_bytes(4, "little").hex() for x in w[gm.H_MD5 : gm.H_MD5 + gm.MD5_WORDS])[:8]
    version = text(words, base, gm.H_VERSION, gm.VERSION_BYTES // 4)
    lines = [f"slot {name}: {magic}, layout {w[gm.H_LAYOUT]}, seq {w[gm.H_SEQ]}, size {w[gm.H_SIZE]}, md5 {md5}..., "
             f"linked for slot {w[gm.H_SLOT]}, version {version!r}"]
    c = w[gm.H_CONFIRMED]
    conf = "confirmed" if c == CONFIRM else ("not confirmed" if c == ERASED else f"confirmed (torn 0x{c:08x})")
    r = w[gm.H_REJECTED]
    rej = "not rejected" if r == ERASED else f"REJECTED ({REJECT.get(r, hex(r))})"
    boots = [BOOT.get(x, hex(x)) for x in w[gm.H_BOOTS : gm.H_BOOTS + gm.MAX_BOOTS] if x != ERASED]
    pairs = [(w[gm.H_ACTIVATIONS + 2 * i], w[gm.H_ACTIVATIONS + 2 * i + 1]) for i in range(gm.ACTIVATION_PAIRS)]
    acts = [(a, b) for a, b in pairs if a != ERASED or b != ERASED]
    lines.append(f"  {conf}, {rej}, boot words {len(boots)}: {', '.join(boots) or '-'}")
    if acts:
        lines.append("  activation pairs: " + ", ".join(
            f"seq {a}" + ("" if b == (~a & ERASED) else f" (torn 0x{b:08x})") for a, b in acts))
    return "\n".join(lines)


def main():
    words = read_words()
    bl = [words[BL_INFO + 4 * i] for i in range(4)]
    blv = bl[1] if bl[0] == gm.BL_INFO_MAGIC and bl[2] == (~gm.BL_INFO_MAGIC & ERASED) else 0
    print(f"bootloader: v{blv}" + ("" if blv else " (no info words: no bootloader of ours)"))
    print(slot(words, 0))
    print(slot(words, 1))
    mode, csr, check = (words[BKP17R + 4 * i] for i in range(3))
    flags = ",".join(n for bit, n in RCC_FLAGS if csr >> bit & 1) or "-"
    ok = "matches" if check == (~csr & ERASED) else "no complement"
    print(f"BKP17R {MODE.get(mode, hex(mode))}; BKP18R 0x{csr:08x} ({flags}), BKP19R {ok}")


if __name__ == "__main__":
    main()
