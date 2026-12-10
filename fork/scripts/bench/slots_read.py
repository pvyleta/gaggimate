"""Read the BlackPill's slot state over SWD without halting the core (SQ-02, firmware-update.md 3, 4.1 and 5.2).

Prints the bootloader's info words, both slot headers (fixed part and flag words) and BKP17R to BKP19R, decoded. Needs the
ST-Link and OpenOCD from PlatformIO; no other OpenOCD session or upload may run at the same time.

Usage: python fork/scripts/bench/slots_read.py
"""
import os
import re
import subprocess
import sys

OCD = os.path.join(os.environ["USERPROFILE"], ".platformio", "packages", "tool-openocd")
SLOT_BASE = (0x08004000, 0x08040000)
BL_INFO = 0x08003FF0
BKP17R = 0x40002894  # RTC base + 0x94; BKP18R and BKP19R follow
MAGIC, CONFIRM, ERASED = 0x31534D47, 0x464E4F43, 0xFFFFFFFF
BOOT = {1: "clean", 2: "failure", 3: "bootloader watchdog"}
REJECT = {1: "crashed", 2: "never confirmed"}
MODE = {0: "empty", 0x54445055: "UPDT (enter update)", 0x4E524C42: "BLRN (in bootloader)"}
RCC_FLAGS = ((31, "lpwr"), (30, "wwdg"), (29, "iwdg"), (28, "software"), (27, "por"), (26, "pin"), (25, "bor"))


def read_words():
    cmds = ["init"]
    for base, count in ((SLOT_BASE[0], 64), (SLOT_BASE[1], 64), (BL_INFO, 4), (BKP17R, 3)):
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
    w = [words[base + 4 * i] for i in range(64)]
    name = "AB"[n]
    if w[0] == ERASED and w[1] == ERASED:
        return f"slot {name}: erased header"
    magic = "GMS1" if w[0] == MAGIC else f"magic 0x{w[0]:08x} (not valid)"
    md5 = "".join(x.to_bytes(4, "little").hex() for x in w[5:9])[:8]
    lines = [f"slot {name}: {magic}, layout {w[1]}, seq {w[2]}, size {w[3]}, md5 {md5}..., linked for slot {w[9]}, "
             f"version {text(words, base, 10, 16)!r}"]
    conf = "confirmed" if w[32] == CONFIRM else ("not confirmed" if w[32] == ERASED else f"confirmed (torn 0x{w[32]:08x})")
    rej = "not rejected" if w[33] == ERASED else f"REJECTED ({REJECT.get(w[33], hex(w[33]))})"
    boots = [BOOT.get(x, hex(x)) for x in w[34:44] if x != ERASED]
    acts = [(w[48 + 2 * i], w[49 + 2 * i]) for i in range(8) if w[48 + 2 * i] != ERASED or w[49 + 2 * i] != ERASED]
    lines.append(f"  {conf}, {rej}, boot words {len(boots)}: {', '.join(boots) or '-'}")
    if acts:
        lines.append("  activation pairs: " + ", ".join(
            f"seq {a}" + ("" if b == (~a & ERASED) else f" (torn 0x{b:08x})") for a, b in acts))
    return "\n".join(lines)


def main():
    words = read_words()
    bl = [words[BL_INFO + 4 * i] for i in range(4)]
    blv = bl[1] if bl[0] == 0x4C424D47 and bl[2] == (~0x4C424D47 & ERASED) else 0
    print(f"bootloader: v{blv}" + ("" if blv else " (no info words: no bootloader of ours)"))
    print(slot(words, 0))
    print(slot(words, 1))
    mode, csr, check = (words[BKP17R + 4 * i] for i in range(3))
    flags = ",".join(n for bit, n in RCC_FLAGS if csr >> bit & 1) or "-"
    ok = "matches" if check == (~csr & ERASED) else "no complement"
    print(f"BKP17R {MODE.get(mode, hex(mode))}; BKP18R 0x{csr:08x} ({flags}), BKP19R {ok}")


if __name__ == "__main__":
    main()
