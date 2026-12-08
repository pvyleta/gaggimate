#!/usr/bin/env bash
# SQ-07 stage 3: boot the real bootloader and a slot A controller image in Renode, headless, for a given virtual time, and
# write the controller's log (every gm_log line, caught at gm_remote_log_append) and Renode's own log to a run folder.
#
# No firmware change: the log comes from a CPU hook at the function that GM_REMOTE_LOG builds already call for every line.
# Needs the two images built first (from the repo root, Git Bash):
#   export PYTHONUTF8=1
#   python -m platformio run -e stm32-bootloader
#   python -m platformio run -e controller-stm32-blackpill-a
#
# Usage: side-quests/SQ-07/renode/run_trial.sh [virtual seconds, default 30]
# Env:   RENODE   path to renode(.exe)   (default: Renode 1.17.1 portable under %LOCALAPPDATA%\renode-sq06)
#        OUT      run folder             (default: a new folder under %LOCALAPPDATA%\renode-sq06\runs; keep runs out of the repo)
#        J1_PORT  put J1 (USART2) on this TCP port, for j1_probe.py or a module-side program
#        WALL_LIMIT  stop Renode after this many wall-clock seconds (default 30 x the virtual time + 120)
set -euo pipefail

SECONDS_TO_RUN="${1:-30}"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
RENODE="${RENODE:-$LOCALAPPDATA/renode-sq06/renode/renode_1.17.1-portable/renode.exe}"
NM="${NM:-$HOME/.platformio/packages/toolchain-gccarmnoneeabi/bin/arm-none-eabi-nm}"
OUT="${OUT:-$LOCALAPPDATA/renode-sq06/runs/$(date +%Y%m%d-%H%M%S)}"
mkdir -p "$OUT"

BOOT_DIR="$ROOT/.pio/build/stm32-bootloader"
APP_DIR="$ROOT/.pio/build/controller-stm32-blackpill-a"
for f in "$BOOT_DIR/firmware.bin" "$BOOT_DIR/firmware.elf" "$APP_DIR/slot.bin" "$APP_DIR/firmware.elf"; do
    [ -f "$f" ] || { echo "missing $f: build the images first" >&2; exit 1; }
done

# Renode on Windows wants Windows paths; cygpath is there in Git Bash, and on Linux the paths stay as they are.
winpath() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else echo "$1"; fi; }

addr() { # address of a symbol in an ELF, as 0x...
    local a
    a="$("$NM" -C "$1" | awk -v s="$2" '{ n = $0; sub(/^[0-9a-f]+ [A-Za-z] /, "", n); if (n == s) { print $1; exit } }')"
    [ -n "$a" ] || { echo "symbol $2 not in $1" >&2; exit 1; }
    echo "0x$a"
}

LOG_APPEND="$(addr "$APP_DIR/firmware.elf" 'gm_remote_log_append(char const*, unsigned int)')"
APP_RESET="$(addr "$APP_DIR/firmware.elf" 'Reset_Handler')"
APP_STOP="$(addr "$APP_DIR/firmware.elf" 'gm_failsafe_stop')"
APP_HARDFAULT="$(addr "$APP_DIR/firmware.elf" 'HardFault_Handler')"
BL_RESET="$(addr "$BOOT_DIR/firmware.elf" 'Reset_Handler')"
BL_UPDATE="$(addr "$BOOT_DIR/firmware.elf" 'boot::runUpdate(gm_slots::SlotState const*)')"

TRACE="$(winpath "$OUT/controller-log.txt")"
: > "$OUT/controller-log.txt"

# The hooks append to the trace file, each line stamped with the virtual time. IronPython 2.7, so no f-strings.
mark() { # address, text
    printf 'cpu AddHook %s "f=open(%s, %s); f.write(%s + str(machine.ElapsedVirtualTime.TimeElapsed) + %s + chr(10)); f.close()"\n' \
        "$1" "'$TRACE'" "'a'" "'['" "'] == $2'"
}
{
    echo "using sysbus"
    printf '$sensors=@%s\n$max31855_cs=@%s\n$ads1015_cs=@%s\n' "$(winpath "$HERE/gaggiuino_v3_sensors.repl")" \
        "$(winpath "$HERE/models/GaggiMax31855.cs")" "$(winpath "$HERE/models/GaggiAds1015.cs")"
    printf '$repl=@%s\n$boot=@%s\n$slot=@%s\n$bootelf=@%s\n$appelf=@%s\n' \
        "$(winpath "$HERE/blackpill_f411ce.repl")" "$(winpath "$BOOT_DIR/firmware.bin")" "$(winpath "$APP_DIR/slot.bin")" \
        "$(winpath "$BOOT_DIR/firmware.elf")" "$(winpath "$APP_DIR/firmware.elf")"
    echo "include @$(winpath "$HERE/gaggimate_blackpill.resc")"
    echo "logFile @$(winpath "$OUT/renode.log")"
    # Every gm_log line: r0 is the text, r1 its length (CR LF included).
    printf 'cpu AddHook %s "a=int(self.GetRegister(0).RawValue); n=int(self.GetRegister(1).RawValue); b=machine.SystemBus.ReadBytes(a, n); f=open(%s, %s); f.write(%s + str(machine.ElapsedVirtualTime.TimeElapsed) + %s + %s.join([chr(x) for x in b]).rstrip() + chr(10)); f.close()"\n' \
        "$LOG_APPEND" "'$TRACE'" "'a'" "'['" "'] '" "''"
    mark "$BL_RESET" 'bootloader Reset_Handler (a reset)'
    mark "$BL_UPDATE" 'bootloader update mode (runUpdate)'
    mark "$APP_RESET" 'slot A Reset_Handler (the bootloader started the application)'
    mark "$APP_STOP" 'gm_failsafe_stop (the application stopped itself)'
    mark "$APP_HARDFAULT" 'HardFault_Handler'
    if [ -n "${J1_PORT:-}" ]; then
        # J1 (USART2) on a TCP server socket: the module side (display-sim's transport, or a probe) connects to it. Raw bytes,
        # no telnet negotiation.
        echo "emulation CreateServerSocketTerminal $J1_PORT \"j1\" false"
        echo "connector Connect sysbus.usart2 j1"
    fi
    echo "emulation RunFor\"$(printf '%02d:%02d:%02d' $((SECONDS_TO_RUN / 3600)) $((SECONDS_TO_RUN % 3600 / 60)) $((SECONDS_TO_RUN % 60)))\""
    echo "quit"
} > "$OUT/run.resc"

echo "run folder: $OUT"
START=$(date +%s)
# A script error leaves Renode waiting for monitor commands, so cap the wall time. -P -1: no telnet monitor port.
timeout "${WALL_LIMIT:-$((SECONDS_TO_RUN * 30 + 120))}" "$RENODE" --disable-gui --plain -P -1 "$(winpath "$OUT/run.resc")" \
    > "$OUT/renode-console.txt" 2>&1 || echo "renode exited with $? (124 = wall-time limit)"
echo "wall time: $(( $(date +%s) - START )) s for ${SECONDS_TO_RUN} s of virtual time"
echo "--- controller log (first 60 lines) ---"
head -60 "$OUT/controller-log.txt"
