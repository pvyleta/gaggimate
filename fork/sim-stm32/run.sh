#!/usr/bin/env bash
# BlackPill sim (SQ-07): boot the real bootloader and a slot A controller image on a simulated STM32F411 in Renode 1.17.1,
# headless. Writes the controller's log (every gm_log line, caught at gm_remote_log_append and stamped with virtual time)
# and Renode's own log to a run folder outside the repo, and prints the controller log as it grows.
#
# Started by `fork/scripts/sim.sh stm32 run` and `stm32 test`, which build the two images and run this in WSL2 or on
# Linux. The image is the board's but for the two waits that sleep_when_idle.py changes; the log hook
# sits on the function that every gm_log line already passes through.
#
# Usage: fork/sim-stm32/run.sh [--for SECONDS] [--heat SETPOINT] [--monitor PORT] [--setup-only]
#   --for SECONDS   run this much virtual time, then quit (default: run until Ctrl+C or SIGTERM)
#   --heat SETPOINT a stand-in for the module on J1 (tests/module.py): it keeps the link up, pings, and sends the
#                   heater gains and this boiler setpoint in C, so the controller heats the simulated boiler
#   --monitor PORT  open Renode's monitor on this telnet port (default: none)
#   --setup-only    only write OUT/setup.resc (machine, images, hooks) for a Robot test to include, then exit
# Either way it first loads setup.resc in a Renode of its own and fails with Renode's message if that does not load: a C#
# model that does not compile, or any other error in the set-up, otherwise leaves Renode waiting without a word (T-64).
# Env:
#   RENODE      Renode. Default: Renode 1.17.1 portable in ~/.local/opt, what fork/scripts/sim.sh stm32 setup installs
#   OUT         run folder. Default: a new folder under ~/.cache/gm-sim/stm32-runs
#   BUILD_DIR   PlatformIO build folder holding env:stm32-bootloader and env:controller-stm32-blackpill-a.
#               Default: the checkout's .pio/build
#   APP_BUILD_DIR  build folder of the slot A image only, for a test-fault build kept apart from the normal one.
#               Default: BUILD_DIR
#   APP_ENV     the env of the slot A image in it. Default: controller-stm32-blackpill-a
#   NM          an nm that reads ARM ELF files. Default: nm
#   WALL_LIMIT  with --for: stop Renode after this many wall-clock seconds (default 30 x the virtual time + 120)
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
RENODE_VERSION=1.17.1

die() {
    echo "run.sh: $*" >&2
    exit 1
}

run_for="" heat="" monitor_port="" setup_only=""
while [[ $# -gt 0 ]]; do
    case "$1" in
    --for) run_for="${2:-}" && shift 2 || die "--for needs a number of seconds" ;;
    --heat) heat="${2:-}" && shift 2 || die "--heat needs a setpoint in C" ;;
    --monitor) monitor_port="${2:-}" && shift 2 || die "--monitor needs a TCP port" ;;
    --setup-only) setup_only=1 && shift ;;
    *) die "unknown option: $1 (usage: run.sh [--for SECONDS] [--heat SETPOINT] [--monitor PORT] [--setup-only])" ;;
    esac
done
for n in "$run_for" "$heat" "$monitor_port"; do
    [[ -z "$n" || "$n" =~ ^[0-9]+$ ]] || die "not a number: $n"
done

RENODE="${RENODE:-$HOME/.local/opt/renode_$RENODE_VERSION-portable/renode}"
NM="${NM:-nm}"
OUT="${OUT:-$HOME/.cache/gm-sim/stm32-runs/$(date +%Y%m%d-%H%M%S)}"
CACHE="$HOME/.cache/gm-sim"
BUILD_DIR="${BUILD_DIR:-$ROOT/.pio/build}"
BOOT_DIR="$BUILD_DIR/stm32-bootloader"
APP_DIR="${APP_BUILD_DIR:-$BUILD_DIR}/${APP_ENV:-controller-stm32-blackpill-a}"
# The generated monitor scripts name files as @path, which Renode ends at whitespace, and the log hooks put a path in a
# Python string literal. Neither can carry a space or a quote, so such a folder is refused here rather than written into a
# set-up that does not load.
for p in "$HERE" "$BUILD_DIR" "$APP_DIR" "$OUT" "$CACHE"; do
    [[ "$p" != *[[:space:]\"\']* ]] ||
        die "Renode cannot take a path with a space or a quote: '$p'. Use a checkout, BUILD_DIR and OUT without them"
done
for f in "$BOOT_DIR/firmware.bin" "$BOOT_DIR/firmware.elf" "$APP_DIR/slot.bin" "$APP_DIR/firmware.elf"; do
    [[ -f "$f" ]] || die "missing $f: build the images first (fork/scripts/sim.sh stm32 build)"
done
[[ -x "$RENODE" ]] || die "no Renode at $RENODE (fork/scripts/sim.sh stm32 setup, or set RENODE)"
mkdir -p "$OUT"

# The register descriptions for the system bus (STM32F40x SVD): register names in the log, and reset values for the
# registers no model covers. Renode's stm32f4.repl downloads it at every load, with no time limit, and a stalled download
# hangs the run, so it is fetched once and kept. The copy is checked against the pin at every run, and a download lands
# under a name of its own and replaces the cached file in one rename, so two first runs at once cannot mix their bytes.
SVD_URL=https://dl.antmicro.com/projects/renode/svd/STM32F40x.svd.gz
SVD_SHA256=d71b3e11c870ec83346eb994e98a57c5eacdf0082d2949ed495d7a3828bf41ec
SVD="$CACHE/STM32F40x.svd.gz"
svd_ok() { [[ -f "$1" ]] && echo "$SVD_SHA256  $1" | sha256sum -c --quiet - >/dev/null 2>&1; }
if ! svd_ok "$SVD"; then
    mkdir -p "$CACHE"
    svd_tmp="$(mktemp "$CACHE/STM32F40x.svd.gz.XXXXXX")"
    curl -fsSL --max-time 60 -o "$svd_tmp" "$SVD_URL" || { rm -f "$svd_tmp"; die "could not download $SVD_URL"; }
    svd_ok "$svd_tmp" || { rm -f "$svd_tmp"; die "$SVD_URL does not match its pinned SHA-256"; }
    mv -f "$svd_tmp" "$SVD"
fi

addr() { # address of a function in an ELF, as 0x...
    local a
    a="$("$NM" -C "$1" | awk -v s="$2" '{ n = $0; sub(/^[0-9a-f]+ [A-Za-z] /, "", n); if (n == s) { print $1; exit } }')"
    [[ -n "$a" ]] || die "symbol $2 not in $1"
    # Clear the Thumb bit: the host's GNU nm prints Thumb functions at their odd symbol value, arm-none-eabi-nm at the
    # even address. Renode's hooks match the program counter, which is even, so an odd address never fires.
    printf '0x%08x\n' $((0x$a & ~1))
}

LOG_APPEND="$(addr "$APP_DIR/firmware.elf" 'gm_remote_log_append(char const*, unsigned int)')"
APP_RESET="$(addr "$APP_DIR/firmware.elf" 'Reset_Handler')"
APP_STOP="$(addr "$APP_DIR/firmware.elf" 'gm_failsafe_stop')"
APP_HARDFAULT="$(addr "$APP_DIR/firmware.elf" 'HardFault_Handler')"
APP_MEMMANAGE="$(addr "$APP_DIR/firmware.elf" 'MemManage_Handler')"
APP_BUSFAULT="$(addr "$APP_DIR/firmware.elf" 'BusFault_Handler')"
APP_USAGEFAULT="$(addr "$APP_DIR/firmware.elf" 'UsageFault_Handler')"
APP_NMI="$(addr "$APP_DIR/firmware.elf" 'NMI_Handler')"
APP_UNUSED_VECTOR="$(addr "$APP_DIR/firmware.elf" 'gm_unused_vector')"
APP_STACK_HOOK="$(addr "$APP_DIR/firmware.elf" 'vApplicationStackOverflowHook')"
APP_PM_BOOT="$(addr "$APP_DIR/firmware.elf" 'gm_postmortem_boot()')"
APP_GATE_OFF="$(addr "$APP_DIR/firmware.elf" 'gm_pump_gate_off()')"
APP_LOOP="$(addr "$APP_DIR/firmware.elf" 'loop')"
APP_CPS="$(addr "$APP_DIR/firmware.elf" 'PSM::cps()')"
APP_SPIN="$(addr "$APP_DIR/firmware.elf" '(anonymous namespace)::recordAndSpin(gm_postmortem::Stop const&)')"
BL_RESET="$(addr "$BOOT_DIR/firmware.elf" 'Reset_Handler')"
BL_UPDATE="$(addr "$BOOT_DIR/firmware.elf" 'boot::runUpdate(gm_slots::SlotState const*)')"

python3 "$HERE/sleep_when_idle.py" "$APP_DIR/slot.bin" "$APP_LOOP" "$APP_CPS" "$OUT/slot.bin" ||
    die "no image to simulate"

LOG="$OUT/controller-log.txt"

# The hooks append to the controller log, each line stamped with the virtual time, and also send the line to Renode's
# log, where a Robot test's log tester sees it, ending in " t=<virtual seconds>". A test takes values and times from these
# lines rather than reading them after a pause: the log tester's pause lands at the end of a quantum, or not at all if the
# line was already logged, and the firmware may have moved on by then. IronPython 2.7, so no f-strings.
HOOK_TIME="self.SyncTime(); t=machine.ElapsedVirtualTime.TimeElapsed"
HOOK_LOG="f=open('$LOG', 'a'); f.write('[' + str(t) + '] ' + s + chr(10)); f.close(); self.InfoLog(s + ' t=%.9f' % t.TotalSeconds)"
mark() { # address, text, then NAME=0xADDRESS for each 32-bit word to log as it reads at that instruction
    local at="$1" expr="'== $2'"
    shift 2
    for word in "$@"; do
        expr+=" + ' ${word%%=*}=0x%08X' % int(machine.SystemBus.ReadDoubleWord(${word#*=}))"
    done
    printf 'cpu AddHook %s "%s; s=%s; %s"\n' "$at" "$HOOK_TIME" "$expr" "$HOOK_LOG"
}
{
    echo "# Written by fork/sim-stm32/run.sh: the BlackPill, its images and the log hooks. Include it, then start the emulation."
    echo "using sysbus"
    # Renode compiles the C# models (models/*.cs) here, before the platform files name them.
    for cs in "$HERE"/models/*.cs; do
        echo "include @$cs"
    done
    printf '$sensors=@%s\n$plant=@%s\n$svd=@%s\n' "$HERE/gaggiuino_v3_sensors.repl" \
        "$HERE/gaggiuino_v3_plant.repl" "$SVD"
    printf '$repl=@%s\n$boot=@%s\n$slot=@%s\n$bootelf=@%s\n$appelf=@%s\n' \
        "$HERE/blackpill_f411ce.repl" "$BOOT_DIR/firmware.bin" "$OUT/slot.bin" \
        "$BOOT_DIR/firmware.elf" "$APP_DIR/firmware.elf"
    echo "include @$HERE/gaggimate_blackpill.resc"
    # The plant's own lines (outputs, boiler, pressure) go into the controller log too, between the firmware's.
    printf 'gpioPortA.plant TraceFile "%s"\n' "$LOG"
    # Every gm_log line: r0 is the text, r1 its length (CR LF included).
    printf 'cpu AddHook %s "%s; a=int(self.GetRegister(0).RawValue); n=int(self.GetRegister(1).RawValue); s=%s.join([chr(x) for x in machine.SystemBus.ReadBytes(a, n)]).rstrip(); %s"\n' \
        "$LOG_APPEND" "$HOOK_TIME" "''" "$HOOK_LOG"
    # The reset flags as the reset left them, before the bootloader reads and clears them; what the bootloader handed the
    # application in BKP18R and BKP19R, before the application reads and clears them (gm_postmortem.cpp).
    mark "$BL_RESET" 'bootloader Reset_Handler (a reset)' RCC_CSR=0x40023874
    mark "$BL_UPDATE" 'bootloader update mode (runUpdate)'
    mark "$APP_RESET" 'slot A Reset_Handler (the bootloader started the application)' BKP18R=0x40002898 BKP19R=0x4000289C
    mark "$APP_STOP" 'gm_failsafe_stop (the application stopped itself)'
    mark "$APP_HARDFAULT" 'HardFault_Handler'
    mark "$APP_MEMMANAGE" 'MemManage_Handler'
    mark "$APP_BUSFAULT" 'BusFault_Handler'
    mark "$APP_USAGEFAULT" 'UsageFault_Handler'
    # The fail-safe's other entries that do not pass through gm_failsafe_stop (gm_failsafe.cpp).
    mark "$APP_NMI" 'NMI_Handler'
    mark "$APP_UNUSED_VECTOR" 'gm_unused_vector (an interrupt nothing handles)'
    mark "$APP_STACK_HOOK" 'vApplicationStackOverflowHook'
    # The post-mortem record as the last stop left it, before this boot counts or clears it. BKPnR holds word n of the layout
    # in gm_postmortem_logic.h: 1 the reason, 2 the detail (a stalled task's number), 3 IPSR, 4 PC, 5 LR, 6 CFSR, 7 HFSR,
    # 8 MMFAR, 10 and 11 a name, 12 the uptime at the stop in ms.
    mark "$APP_PM_BOOT" 'gm_postmortem_boot (the record of the last stop)' REASON=0x40002854 DETAIL=0x40002858 \
        IPSR=0x4000285C PC=0x40002860 LR=0x40002864 CFSR=0x40002868 HFSR=0x4000286C MMFAR=0x40002870 NAME0=0x40002878 \
        NAME1=0x4000287C UPMS=0x40002880
    # T-71: an off command driving the pump's gate (PA1) low itself, with GPIOA's output data register as the call found it.
    mark "$APP_GATE_OFF" 'gm_pump_gate_off (an off command drives the pump gate low)' ODR=0x40020014
    # The end of every stop drives the outputs off again and again until the watchdog's reset. At 96 MIPS those 2 s of
    # register writes took longer to simulate than the rest of the test. From here it runs at 1 MIPS, some thousand passes a
    # second, until the reset, where the RCC model sets the speed again.
    printf 'cpu AddHook %s "self.PerformanceInMips = 1"\n' "$APP_SPIN"
} >"$OUT/setup.resc"

# Loads the set-up and quits. Renode's monitor on the console prints the error, and stops at the end of its input, so a
# set-up that fails to load ends at once rather than waiting; the marker tells it from one that loaded. The console ends
# its lines in CR CR LF.
{
    echo "include @$OUT/setup.resc"
    echo "python \"print('gm-setup-loaded')\""
    echo "quit"
} >"$OUT/check.resc"
if ! timeout 120 "$RENODE" --disable-gui --plain --console -P -1 "$OUT/check.resc" </dev/null >"$OUT/check.txt" 2>&1 ||
    ! tr -d '\r' <"$OUT/check.txt" | grep -qx 'gm-setup-loaded'; then
    grep -v '^\[[0-9:.]*\] \[INFO\]' "$OUT/check.txt" | tail -40 >&2
    die "the set-up does not load in Renode (above; whole output in $OUT/check.txt)"
fi
: >"$LOG" # the check's plant has written to it
if [[ -n "$setup_only" ]]; then
    echo "$OUT/setup.resc"
    exit 0
fi

{
    echo "logFile @$OUT/renode.log"
    echo "include @$OUT/setup.resc"
    if [[ -n "$heat" ]]; then
        echo "include @$HERE/tests/module.py"
        echo "module_start $heat"
    fi
    if [[ -n "$run_for" ]]; then
        printf 'emulation RunFor "%02d:%02d:%02d"\nquit\n' $((run_for / 3600)) $((run_for % 3600 / 60)) $((run_for % 60))
    else
        echo "start"
    fi
} >"$OUT/run.resc"

echo "run folder: $OUT"
echo "controller log: $LOG"
[[ -n "$heat" ]] && echo "module stand-in on J1, boiler setpoint $heat C"
[[ -n "$monitor_port" ]] && echo "Renode monitor on telnet port $monitor_port"
renode_args=(--disable-gui --plain -P "${monitor_port:--1}" "$OUT/run.resc")
start=$(date +%s)
if [[ -n "$run_for" ]]; then
    # An error the set-up check cannot see (one in run.resc) leaves Renode waiting for monitor commands: cap the wall time.
    timeout "${WALL_LIMIT:-$((run_for * 30 + 120))}" "$RENODE" "${renode_args[@]}" >"$OUT/renode-console.txt" 2>&1 </dev/null &
else
    echo "running until stopped (Ctrl+C, or fork/scripts/sim.sh stm32 stop)"
    "$RENODE" "${renode_args[@]}" >"$OUT/renode-console.txt" 2>&1 </dev/null &
fi
renode_pid=$!
# A background job in a script ignores Ctrl+C, so pass it on as SIGTERM.
stopped=""
stop_renode() {
    stopped=1
    kill "$renode_pid" 2>/dev/null || true
}
trap stop_renode INT TERM
echo "--- controller log ---"
tail -n +1 -f --pid="$renode_pid" "$LOG" || true
status=0
wait "$renode_pid" || status=$?
# A signal cuts a wait short, so wait until Renode has really gone.
while kill -0 "$renode_pid" 2>/dev/null; do
    status=0
    wait "$renode_pid" || status=$?
done
echo "---"
if [[ -n "$stopped" || "$status" == 143 || (-z "$run_for" && "$status" == 0) ]]; then
    echo "stopped"
elif [[ "$status" == 124 ]]; then
    echo "Renode hit the wall-time limit (WALL_LIMIT)"
elif [[ "$status" != 0 ]]; then
    echo "Renode exited with $status; see $OUT/renode-console.txt"
fi
if [[ -n "$run_for" ]]; then
    echo "wall time: $(($(date +%s) - start)) s for $run_for s of virtual time"
fi
[[ -s "$LOG" ]] || echo "warning: the controller log is empty; see $OUT/renode-console.txt" >&2
