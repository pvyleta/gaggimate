#!/usr/bin/env bash
# Desktop simulators in WSL2, for any checkout (SQ-07): the display firmware (upstream's display-sim, sim/README.md) and
# the BlackPill controller (the real bootloader and slot A image in Renode, fork/sim-stm32/README.md).
#
# Runs from Git Bash (what agents use), from PowerShell as `bash fork/scripts/sim.sh ...` (that `bash` is WSL's), or in an
# Ubuntu terminal. Each checkout gets a folder in ~/.cache/gm-sim/ inside WSL. The display simulator is built there,
# from a copy of the checkout that every build first brings up to date, because WSL reads the Windows disk slowly
# (T-62). Edit the checkout, never the copy: the next build overwrites the copy. Windows and WSL builds never share a
# .pio folder. Simulator state (settings, profiles, shot history) stays in the checkout's sim_data/ (git-ignored).
#
#   fork/scripts/sim.sh setup                 one-time: Ubuntu packages and PlatformIO (safe to run again)
#   fork/scripts/sim.sh build                 build display-sim; rebuilds the web UI bundle first if web/ is newer
#   fork/scripts/sim.sh --wide COMMAND ...    build, run, shot or test the wide display's simulator (display-sim-wide,
#                                        536x240, ADR 47) in place of the round one
#   fork/scripts/sim.sh --panel COMMAND ...   the same with the wide display's own driver on a stand-in panel
#                                        (display-sim-wide-panel): its slides run, and PanelDriverTests with them
#   fork/scripts/sim.sh run [--headless] [--ap] [--sd] [--ota-offer] [--wait SECONDS]
#                                        build, wait for its turn, then run until stopped; web UI on
#                                        http://127.0.0.1:8080/
#                                        --headless: no window   --ap: start without Wi-Fi credentials (setup wizard)
#                                        --sd: simulate an SD card (sim_data/sdcard)
#                                        --ota-offer: the update check finds an update (nothing is downloaded)
#                                        --wait: give up waiting after this long (default 1800; 0: don't wait)
#   fork/scripts/sim.sh wait [SECONDS]        return when this checkout's simulator listens (default: within 1800 s)
#   fork/scripts/sim.sh shot FILE [MS]        build, wait for its turn, render MS ms (default 4000) without a window, save
#                                        the screen to FILE (.png, or .bmp), then exit
#   fork/scripts/sim.sh test [--upstream [REF]] [-- [-k PATTERN] [-v] [-f]]
#                                        build, wait for its turn, then start the simulator on an empty state (not
#                                        the checkout's sim_data/) and run the tests in fork/scripts/sim_tests/ against it
#                                        (T-85); exits non-zero if one fails. --upstream: the same tests on
#                                        upstream's firmware at REF (default: the merge base with upstream/master),
#                                        without the fork's features, built with this checkout's web UI bundle.
#                                        After --: run_suite.py's -k PATTERN (as unittest's), -v, -f, --jobs N, --speed X
#   fork/scripts/sim.sh status                show which checkout's simulator runs, and which runs are queued
#   fork/scripts/sim.sh stop [--force]        stop this checkout's simulator, and cancel its runs that have not started yet;
#                                        --force also stops another checkout's simulator
#   fork/scripts/sim.sh webui                 rebuild the web UI bundle now
#   fork/scripts/sim.sh reset                 delete this checkout's sim_data/
#
# Only one display simulator runs at a time, because every one listens on port 8080: run, shot and test take turns.
# Until `wait` returns, port 8080 may be another checkout's simulator. A checkout with an older copy of this script does not
# queue, and its stop stops any simulator.
#
# BlackPill sim (Renode 1.17.1 in WSL2; the images of a checkout on the Windows disk are built on Windows, so they carry
# the real version). It also runs on plain Linux, such as the fork's CI (job stm32-sim, T-87): there the images are built
# with that machine's PlatformIO. The display simulator's commands above still need WSL and Windows.
#   fork/scripts/sim.sh stm32 setup           one-time: Renode 1.17.1 (Linux portable, checksum-pinned) in ~/.local/opt and a
#                                        Python venv for its Robot tests (safe to run again; run and test do it too)
#   fork/scripts/sim.sh stm32 build           build env:stm32-bootloader and env:controller-stm32-blackpill-a
#   fork/scripts/sim.sh stm32 run [--for SECONDS] [--heat SETPOINT] [--monitor PORT] [--no-build]
#                                        build, then boot both images and print the controller log; runs until stopped,
#                                        or for SECONDS of virtual time. --heat: a stand-in
#                                        for the module on J1 that makes the controller heat the simulated boiler to
#                                        SETPOINT C. --monitor: Renode's monitor on a telnet port. Run folders:
#                                        ~/.cache/gm-sim/<checkout>/stm32-runs/
#   fork/scripts/sim.sh stm32 test [--no-build] [--jobs N] [--slow] [--shard N/M | ROBOT FILE...]
#                                        build, then run the Robot tests in fork/sim-stm32/tests/ with renode-test; exits
#                                        non-zero if one fails. Also builds the test-fault slot A image
#                                        (env:controller-stm32-blackpill-faulttest-a) into .pio/build-faulttest for
#                                        fault_traps.robot and safety.robot. Without files: every file, longest
#                                        first by tests/weights.txt, leaving out the tests tagged slow unless --slow
#                                        (pull-request CI leaves them out; the nightly CI run and the checks before a
#                                        release run them, fork/sim-stm32/README.md). --shard N/M: the same for CI's shard N
#                                        of M (fork/scripts/ci/shard_robot.py). Named files run whole, slow tests included.
#                                        --jobs: run N Robot files at once, each in its own Renode (default 1). While it runs it prints a line
#                                        every GM_STM32_HEARTBEAT seconds (default 60): the Robot files running, their CPU
#                                        time and the newest output. With GM_STM32_TEST_LIMIT=SECONDS it stops the tests
#                                        after that long, names the files still running and exits 124 (T-97)
#   fork/scripts/sim.sh stm32 status          list every Renode that runs, a stm32 run's or a stm32 test's, with its folder
#   fork/scripts/sim.sh stm32 stop            stop the stm32 run, whichever checkout started it (a test run is left alone)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)" # physical, as /proc reports a process's directory
SIM_PATTERN='^/[^ ]*/gm-sim/[^ ]*/build/display-sim[^/ ]*/program'
PORT=8080
# 127.0.0.1, not localhost: Windows resolves localhost to ::1 first, and WSL2's NAT mode forwards only IPv4, so every
# request from Windows to localhost waits for the IPv6 attempt to fail (0.2 s with curl, 2 s with Python; L-188).
URL="http://127.0.0.1:$PORT/"

die() {
    echo "sim.sh: $*" >&2
    exit 1
}
say() { echo "sim.sh: $*"; }
in_wsl() { grep -qi microsoft /proc/version 2>/dev/null; }

# Where messages name a file: as Windows sees it in WSL, as it is on plain Linux.
shown_path() { if in_wsl; then wslpath -w "$1"; else echo "$1"; fi; }

# --- Windows side (Git Bash): hand everything to WSL ----------------------------------------------------------------
# Plain Linux, such as a CI runner, skips this and runs the Linux side below itself.
if ! in_wsl && [[ "$(uname -s)" != Linux ]]; then
    case "$(uname -s)" in
    MINGW* | MSYS*) ;;
    *) die "run this from Git Bash, PowerShell (bash fork/scripts/sim.sh), an Ubuntu terminal or on Linux" ;;
    esac
    command -v wsl.exe >/dev/null || die "WSL is not installed (PowerShell as administrator: wsl --install)"
    # A Windows path (C:/... or Git Bash's /c/...) as WSL sees it: /mnt/c/...
    to_wsl() {
        local p
        p="$(cygpath -am "$1")"
        printf '/mnt/%s%s' "$(printf %s "${p:0:1}" | tr '[:upper:]' '[:lower:]')" "${p:2}"
    }
    wsl_script="$(to_wsl "$ROOT")/fork/scripts/sim.sh"
    # --wide or --panel goes on to WSL as it came, taken off here only so that shot below finds its FILE.
    wide=()
    if [[ "${1:-}" == --wide || "${1:-}" == --panel ]]; then
        wide=("$1")
        shift
    fi
    # shot's FILE, which WSL could not find as Git Bash or Windows writes it (T-63).
    if [[ "${1:-}" == shot && -n "${2:-}" ]]; then set -- shot "$(to_wsl "$2")" "${@:3}"; fi
    distro=()
    [[ -n "${GM_SIM_DISTRO:-}" ]] && distro=(-d "$GM_SIM_DISTRO")
    # WSL hands on only the variables that WSLENV names, so a build time the caller pinned would not reach do_build.
    if [[ -n "${SOURCE_DATE_EPOCH:-}" ]]; then
        export SOURCE_DATE_EPOCH WSLENV="${WSLENV:+$WSLENV:}SOURCE_DATE_EPOCH"
    fi
    # -e runs bash directly; without it wsl.exe hands the line to a login shell, which expands $ and quotes again.
    exec env MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*' wsl.exe "${distro[@]}" --cd "$(pwd -W)" -e bash "$wsl_script" "${wide[@]}" "$@"
fi

# --- Linux side (WSL, or plain Linux) ---------------------------------------------------------------------------------
CHECKOUT_ID="$(basename "$ROOT")-$(printf %s "$ROOT" | md5sum | cut -c1-6)"
WORKSPACE="$HOME/.cache/gm-sim/$CHECKOUT_ID"
VENV="$HOME/.venvs/pio"
PIO="$VENV/bin/pio"
SIM_ENV="display-sim" # display-sim-wide with --wide
PROG="$WORKSPACE/build/$SIM_ENV/program"
GIT_BASH="/mnt/c/Program Files/Git/bin/bash.exe"
GIT_EXE="/mnt/c/Program Files/Git/cmd/git.exe"
PACKAGES=(build-essential libsdl2-dev nodejs python3-venv python3-pil rsync)

# Where the display simulator is built from. A checkout on the Linux disk is built in place.
SRC="$ROOT"
[[ "$ROOT" == /mnt/* ]] && SRC="$WORKSPACE/tree"
# Left out of the copy: what no build reads and can be large (git data, the Windows build output, the session
# worktrees under .claude/, the web app's packages and output), sim_data/ (the simulator runs in the checkout, so its
# state stays there), and the two headers the build writes itself, which --delete would otherwise remove each time.
SRC_EXCLUDES=(--exclude=/.git --exclude=/.pio --exclude=/.claude --exclude=node_modules/ --exclude=/web/dist/
    --exclude=/sim_data/ --exclude=/out/ --exclude=/src/version.h --exclude='/src/version.h.*.tmp'
    --exclude=/src/display/webassets/machine_profile_schema.h)
SIM_LOCK="$HOME/.cache/gm-sim/display.lock"
WAIT_DEFAULT=1800
# fork/scripts/sim.sh test: where the simulator runs (a new folder each time, its sim_data/ inside), upstream's sources and
# build, and the one package the tests need beyond Python (fork/scripts/bench/gm.py talks to /ws through it).
TEST_TMP="$WORKSPACE/tmp"
UPSTREAM_TREE="$WORKSPACE/upstream-tree"
UPSTREAM_WORKSPACE="$WORKSPACE/upstream"
TEST_PACKAGES=(websocket-client==1.8.0)

# BlackPill sim. The portable build bundles .NET and runs with invariant globalization, so it needs no Ubuntu packages
# beyond the ones above (checked on Ubuntu 26.04). The checksum is the one GitHub lists for the asset.
RENODE_VERSION=1.17.1
RENODE_TARBALL="renode-$RENODE_VERSION.linux-portable.tar.gz"
RENODE_URL="https://github.com/renode/renode/releases/download/v$RENODE_VERSION/$RENODE_TARBALL"
RENODE_SHA256=ac94177678f0ad8f76f0a95bb1b8ad666b448d9a71545b1a06c80b3a847f8d9c
RENODE_DIR="$HOME/.local/opt/renode_$RENODE_VERSION-portable"
RENODE_VENV="$HOME/.venvs/renode"
STM32_ENVS=(stm32-bootloader controller-stm32-blackpill-a)
# The test-fault slot A image for fork/sim-stm32/tests/fault_traps.robot and safety.robot. A build folder of its own: the extra
# flag changes PlatformIO's project checksum, which would otherwise wipe .pio/build and the normal images in it. Fault 3 ten
# seconds after boot; each test writes the kind it wants into the image's RAM.
STM32_FAULTTEST_ENV=controller-stm32-blackpill-faulttest-a
STM32_FAULTTEST_DIR="$ROOT/.pio/build-faulttest"
STM32_FAULTTEST_FLAGS="-DGM_STM32_TEST_FAULT_KIND=3 -DGM_STM32_TEST_FAULT_DELAY_MS=10000"
# Every Renode, and the one a stm32 run starts. renode-test starts its own with other arguments.
RENODE_PATTERN="^$RENODE_DIR/renode( |$)"
STM32_PATTERN="^$RENODE_DIR/renode --disable-gui .*/gm-sim/[^ ]*/stm32-runs/"

running_pids() { pgrep -f "$SIM_PATTERN" || true; }

checkout_of() { readlink "/proc/$1/cwd" 2>/dev/null || echo '?'; }
# A simulator runs in its checkout, or in the checkout's workspace for fork/scripts/sim.sh test.
is_own_folder() { [[ "$1" == "$ROOT" || "$1" == "$WORKSPACE"/* ]]; }
port_taken() { ss -Hltn "sport = :$PORT" | grep -q .; }

describe_running() {
    local pid
    for pid in $(running_pids); do
        echo "pid $pid, checkout $(checkout_of "$pid"), up $(ps -o etime= -p "$pid" | tr -d ' ')"
    done
}

own_running_pids() {
    local pid
    for pid in $(running_pids); do
        if is_own_folder "$(checkout_of "$pid")"; then echo "$pid"; fi
    done
}

# Is process $1 a `sim.sh run`, `shot` or `test`? Sets script to the path it was started with.
is_run_process() {
    local argv=()
    mapfile -d '' -t argv 2>/dev/null <"/proc/$1/cmdline" || return 1
    [[ "${argv[0]:-}" == *bash && "${argv[1]:-}" == *sim.sh && "${argv[2]:-}" =~ ^(run|shot|test)$ ]] || return 1
    script="${argv[1]}"
}

# Prints "PID<tab>STATE<tab>CHECKOUT" for every run, shot or test that stop can still cancel. It is read from the
# process list, so nothing can go stale. File descriptor 9 tells how far it is: not open, building; open on the lock file, waiting, or
# starting once it holds the lock; open on /dev/null, a shot that is only saving its picture, which is left alone. A run
# that has started is the simulator itself (exec) and no longer matches.
queued_runs() {
    local pid parent script root state held
    for pid in $(pgrep -f 'sim\.sh (run|shot|test)' || true); do
        [[ "$pid" != "$$" ]] && is_run_process "$pid" || continue
        # Subshells carry their script's command line: skip this process's own and other runs'.
        parent="$(ps -o ppid= -p "$pid" | tr -d ' ')" || continue
        [[ "$parent" != "$$" ]] || continue
        if (is_run_process "$parent"); then continue; fi
        [[ "$script" == /* ]] || script="$(checkout_of "$pid")/$script"
        # This script is fork/scripts/sim.sh; a checkout from before the move to fork/ (#210) has it at scripts/sim.sh.
        root="$(cd "$(dirname "$script")" 2>/dev/null && pwd -P)" || continue
        case "$root" in */fork/scripts) root="${root%/fork/scripts}" ;; *) root="${root%/scripts}" ;; esac
        state=building
        held="$(readlink "/proc/$pid/fd/9" 2>/dev/null || true)"
        [[ "$held" != /dev/null ]] || continue
        if [[ "$held" == "$SIM_LOCK" ]]; then
            state=waiting
            if grep -q '^lock:' "/proc/$pid/fdinfo/9" 2>/dev/null; then state=starting; fi
        fi
        printf '%s\t%s\t%s\n' "$pid" "$state" "$root"
    done
}

own_run_queued() { queued_runs | cut -f3 | grep -xF "$ROOT" >/dev/null; }

# Is the listener on the port one of this checkout's simulators, not just any program?
own_sim_listens() {
    local pid
    for pid in $(own_running_pids); do
        if ss -Hltnp "sport = :$PORT" | grep "pid=$pid," >/dev/null; then return 0; fi
    done
    return 1
}

# Two builds in one workspace would trip over each other, and a second run would wait for this checkout's own first one.
require_no_own_sim() {
    # The queue first: a run that starts between the two looks is then still seen.
    ! own_run_queued || die "this checkout already has a run or shot queued; fork/scripts/sim.sh stop cancels it"
    [[ -z "$(own_running_pids)" ]] || die "this checkout's simulator is already running; stop it first: fork/scripts/sim.sh stop"
}

# Process $1 and everything started from it.
process_tree() {
    local child
    echo "$1"
    for child in $(pgrep -P "$1" || true); do process_tree "$child"; done
}

# Ends the processes and returns when they are gone, by force after 5 s.
end_processes() {
    kill "$@" 2>/dev/null || true
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        kill -0 "$@" 2>/dev/null || return 0
        sleep 0.5
    done
    kill -9 "$@" 2>/dev/null || true
}

# Waits until no simulator runs, then takes the lock. The lock is on file descriptor 9, which the exec of the simulator
# keeps, so the kernel releases it when the simulator ends, however it ends. A simulator started by an older copy of
# this script holds no lock, so the processes and the port are checked too.
take_sim() {
    local max="$1" start=$SECONDS told=-60 waited holder
    mkdir -p "$(dirname "$SIM_LOCK")"
    exec 9>>"$SIM_LOCK"
    while true; do
        if flock -n 9; then
            if [[ -z "$(running_pids)" ]]; then
                ! port_taken || die "port $PORT is taken by another program"
                return
            fi
            flock -u 9
        fi
        holder="$(describe_running | head -1 || true)"
        holder="${holder:-another run that is just starting}"
        waited=$((SECONDS - start))
        ((waited < max)) || die "the simulator is still taken after $waited s: $holder"
        if ((waited - told >= 60)); then
            say "waiting for the simulator ($waited s so far, gives up at $max s): $holder"
            told=$waited
        fi
        sleep 2
    done
}

do_setup() {
    if ! dpkg -s "${PACKAGES[@]}" >/dev/null 2>&1; then
        say "installing Ubuntu packages: ${PACKAGES[*]}"
        local install="export DEBIAN_FRONTEND=noninteractive; apt-get update -qq && apt-get install -y -qq ${PACKAGES[*]}"
        if [[ $EUID -eq 0 ]]; then
            bash -c "$install"
        elif command -v wsl.exe >/dev/null; then
            # Windows interop: root without a password prompt.
            wsl.exe -d "$WSL_DISTRO_NAME" -u root -e bash -c "$install"
        else
            sudo bash -c "$install"
        fi
    fi
    if [[ ! -x "$PIO" ]]; then
        say "installing PlatformIO in $VENV"
        python3 -m venv "$VENV"
        "$VENV/bin/pip" install -q platformio
    fi
    ensure_test_packages
    say "ready: $("$PIO" --version), $(gcc --version | head -1), SDL $(sdl2-config --version)"
}

ensure_test_packages() {
    "$VENV/bin/python" -c 'import websocket' 2>/dev/null && return
    say "installing ${TEST_PACKAGES[*]} in $VENV, for fork/scripts/sim.sh test"
    "$VENV/bin/pip" install -q "${TEST_PACKAGES[@]}"
}

# Looks at the copy where there is one: it keeps the checkout's modification times and is faster to search. The
# placeholder that fork/scripts/dev/prepare_checkout.py writes in a new checkout (scripts/embed_webui.py --stub) holds no
# assets, so it counts as stale too, or the simulator would serve no page (#226).
webui_stale() {
    local bin="$SRC/src/display/webassets/web_ui.bin" manifest="$SRC/src/display/webassets/web_ui_manifest.h"
    [[ -f "$bin" && -f "$manifest" ]] || return 0
    ! grep -q 'WEB_ASSETS_COUNT = 0u;' "$manifest" || return 0
    [[ -n "$(find "$SRC/web" -path "$SRC/web/node_modules" -prune -o -path "$SRC/web/dist" -prune -o \
        -type f -newer "$bin" -print -quit)" ]]
}

# Brings the copy up to date with the checkout. --delete, so that a source file deleted or renamed in the checkout is
# not compiled from the copy.
sync_src() {
    [[ "$SRC" != "$ROOT" ]] || return 0
    command -v rsync >/dev/null || die "rsync is missing: fork/scripts/sim.sh setup"
    mkdir -p "$SRC"
    # --modify-window=-1 compares modification times to the nanosecond: by default rsync compares whole seconds, and
    # would skip an edit that kept the file's size within the second of the last copy.
    local rc try
    for try in 1 2 3; do
        rc=0
        rsync -a --delete --modify-window=-1 "${SRC_EXCLUDES[@]}" "$ROOT/" "$SRC/" || rc=$?
        # 24: a file vanished while it was being copied, such as an editor's temporary file. Its old copy may then
        # still be in $SRC, so copy again rather than compile it.
        [[ $rc == 24 ]] || break
    done
    [[ $rc == 0 ]] || die "could not copy the checkout to $SRC (rsync exit $rc after $try tries)"
}

# Runs a command line in Git Bash on Windows, from this checkout.
in_git_bash() {
    # The Windows side above turns Git Bash's path conversion off to start wsl.exe, and WSL hands that environment on to
    # the Windows programs started from here. Turn conversion back on, or Python gets /c/Users/... paths as they are and
    # reads them as C:\c\Users\...
    "$GIT_BASH" -lc "unset MSYS_NO_PATHCONV MSYS2_ARG_CONV_EXCL; cd '$(wslpath -m "$ROOT")' && PYTHONUTF8=1 $1"
}

do_webui() {
    # The web UI is built on Windows: web/node_modules holds Windows binaries, and npm ci in WSL would replace them.
    [[ "$ROOT" == /mnt/* && -x "$GIT_BASH" ]] ||
        die "build the web UI on Windows first, in Git Bash: scripts/build_webui.sh"
    say "building the web UI bundle (Windows, Git Bash)"
    in_git_bash "scripts/build_webui.sh"
}

# PlatformIO deletes the build folder whenever the names of the source files under src/, include/ and lib/ change (its
# project checksum, taken before the build starts). In a new checkout two pre: scripts of display-sim create such files
# during the first build, so the second build would find a new list and compile everything again. Create them up front,
# in the tree that is built ($SRC: the copy leaves both out). auto_firmware_version.py replaces the placeholder
# version.h before anything compiles; the schema script writes only when its content changes.
create_generated_sources() {
    local tree="${1:-$SRC}"
    python3 "$tree/scripts/generate_machine_profile_schema.py"
    [[ -f "$tree/src/version.h" ]] || printf '#pragma once\n' >"$tree/src/version.h"
}

# One build of a checkout at a time: a second one would re-copy and delete files under the first one's compiler, and
# both write the same PlatformIO workspace. File descriptor 8 holds the lock, apart from the simulator's 9; the kernel
# drops it if the build dies.
do_build() {
    [[ -x "$PIO" ]] || die "not set up yet: fork/scripts/sim.sh setup"
    mkdir -p "$WORKSPACE"
    exec 8>>"$WORKSPACE/build.lock"
    if ! flock -n 8; then
        say "waiting for this checkout's other build to finish"
        flock 8
    fi
    build_locked
    exec 8>&- # closed, so that the simulator started next does not keep it
}

build_locked() {
    sync_src
    if webui_stale; then
        do_webui
        sync_src
    fi
    create_generated_sources
    # Linux git cannot read a worktree made by Windows git, and the copy has no git data, so the build prints "not a
    # git repository" and stamps an empty version. Harmless here: the simulator's update code is a stub.
    # A fixed build time (SOURCE_DATE_EPOCH, read by scripts/auto_firmware_version.py and GCC) keeps src/version.h the
    # same from one build to the next; with the current time, every build would recompile the files that include it. Nothing
    # in the firmware reads BUILD_TIMESTAMP. HEAD's commit time would be nicer, but git cannot read this worktree here.
    local epoch="${SOURCE_DATE_EPOCH:-0}"
    if [[ "$SRC" == "$ROOT" ]]; then
        (cd "$ROOT" && SOURCE_DATE_EPOCH="$epoch" PLATFORMIO_WORKSPACE_DIR="$WORKSPACE" "$PIO" run -e "$SIM_ENV")
        return
    fi
    # Compiler messages name the copy's files. Name the checkout's instead, so that a fix goes where it is kept.
    local from to
    from="$(printf '%s/' "$SRC" | sed 's/[][\.*^$|]/\\&/g')"
    to="$(printf '%s/' "$ROOT" | sed 's/[\&|]/\\&/g')"
    (cd "$SRC" && SOURCE_DATE_EPOCH="$epoch" PYTHONUNBUFFERED=1 PLATFORMIO_WORKSPACE_DIR="$WORKSPACE" \
        "$PIO" run -e "$SIM_ENV") 2>&1 | sed -u "s|$from|$to|g"
}

do_run() {
    local headless="" args=() max=$WAIT_DEFAULT
    while [[ $# -gt 0 ]]; do
        case "$1" in
        --headless) headless=1 ;;
        --ap) args+=(--ap) ;;
        --sd) export GAGGIMATE_SIM_SD=1 ;;
        --ota-offer) export GAGGIMATE_SIM_OTA_OFFER=1 ;;
        --wait)
            [[ "${2:-}" =~ ^[0-9]+$ ]] || die "--wait needs a number of seconds"
            max=$((10#$2)) # decimal: 08 is not octal
            shift
            ;;
        *) die "unknown option for run: $1" ;;
        esac
        shift
    done
    require_no_own_sim
    [[ "$max" != 0 || -z "$(running_pids)" ]] || die "a simulator is already running: $(describe_running)"
    # Build before queueing for the port: builds of different checkouts do not disturb each other.
    do_build
    take_sim "$max"
    [[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] || headless=1
    [[ -n "$headless" ]] && export SDL_VIDEODRIVER=offscreen
    say "starting; web UI on $URL (stop: Ctrl+C, close the window, or fork/scripts/sim.sh stop)"
    cd "$ROOT"
    exec "$PROG" "${args[@]}"
}

# Returns once this checkout's simulator listens, so that a test does not talk to another checkout's.
do_wait() {
    local max="${1:-$WAIT_DEFAULT}" start=$SECONDS waited
    [[ "$max" =~ ^[0-9]+$ ]] || die "usage: fork/scripts/sim.sh wait [SECONDS]"
    max=$((10#$max))
    while true; do
        if [[ -n "$(own_running_pids)" ]] && port_taken; then
            # The simulator stays up when it cannot get the port, and does not try again.
            own_sim_listens ||
                die "another program holds port $PORT, not this checkout's simulator; stop yours and run it again"
            say "this checkout's simulator is up: $URL"
            return
        fi
        waited=$((SECONDS - start))
        # 30 s of grace for a run started in the background a moment ago. Look at the queue first, then at the running
        # processes: a run that starts between the two looks is then still seen.
        if ((waited >= 30)) && ! own_run_queued && [[ -z "$(own_running_pids)" ]]; then
            die "no run from this checkout is queued or running; see that run's output"
        fi
        ((waited < max)) || die "this checkout's simulator did not come up within $max s (fork/scripts/sim.sh status)"
        sleep 2
    done
}

do_shot() {
    local out="${1:-}" ms="${2:-4000}"
    [[ -n "$out" ]] || die "usage: fork/scripts/sim.sh shot FILE.png [MS]"
    [[ "$ms" =~ ^[0-9]+$ ]] || die "MS must be a number of milliseconds"
    [[ -d "$(dirname "$out")" ]] || die "no folder $(dirname "$out") to save $out in"
    require_no_own_sim
    do_build
    take_sim "$WAIT_DEFAULT"
    local bmp="/tmp/gm-sim-shot-$$.bmp" log="/tmp/gm-sim-shot-$$.log"
    if ! (cd "$ROOT" && SDL_VIDEODRIVER=offscreen "$PROG" --screenshot "$bmp" "$ms" >"$log" 2>&1) || [[ ! -f "$bmp" ]]; then
        tail -20 "$log" >&2
        die "the simulator wrote no screenshot"
    fi
    trap '' TERM     # a stop that saw this shot a moment ago must not cut off the saving
    exec 9>/dev/null # the next one's turn; stop now leaves this shot to save its picture
    rm -f "$log"
    # PIL writes the format the name asks for, .bmp included.
    python3 -c 'import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[2])' "$bmp" "$out" ||
        die "could not save $out; the picture is still in $bmp"
    rm -f "$bmp"
    say "screenshot saved: $(shown_path "$(realpath "$out")")"
}

# Git for this checkout. Linux git cannot read a worktree made by Windows git, so a checkout on the Windows disk asks
# Windows git, through WSL's interop; its output reaches this side byte for byte.
checkout_git() {
    if [[ "$ROOT" == /mnt/* ]]; then
        "$GIT_EXE" -C "$(wslpath -w "$ROOT")" "$@"
    else
        git -C "$ROOT" "$@"
    fi
}

# Builds upstream's display-sim at $1 (default: the merge base with upstream/master) from a tree of its own, in
# $UPSTREAM_WORKSPACE. Upstream's web UI would need its own npm install, so the build embeds this checkout's bundle: the
# tests compare the firmware, and the web UI's own tests run in web/.
build_upstream() {
    local ref="${1:-}" commit assets file
    if [[ -z "$ref" ]]; then
        commit="$(checkout_git merge-base HEAD upstream/master | tr -d '\r')" ||
            die "no merge base with upstream/master; fetch it first: git fetch upstream"
    else
        commit="$(checkout_git rev-parse --verify --quiet "$ref^{commit}" | tr -d '\r')" || die "no commit $ref here"
    fi
    say "upstream's firmware at $(checkout_git log -1 --format='%h %s' "$commit" | tr -d '\r')"
    if [[ "$(cat "$UPSTREAM_TREE/.gm-commit" 2>/dev/null)" != "$commit" ]]; then
        rm -rf "$UPSTREAM_TREE"
        mkdir -p "$UPSTREAM_TREE"
        checkout_git archive --format=tar "$commit" | tar -x -C "$UPSTREAM_TREE"
        echo "$commit" >"$UPSTREAM_TREE/.gm-commit"
    fi
    sync_src
    if webui_stale; then
        do_webui
        sync_src
    fi
    # The bundle and the manifest that WebUIPlugin.cpp includes, as scripts/build_webui.sh writes them.
    assets="src/display/webassets"
    for file in web_ui.bin web_ui_manifest.h; do
        [[ -f "$SRC/$assets/$file" ]] || die "no $assets/$file in $SRC; build the web UI: fork/scripts/sim.sh webui"
        mkdir -p "$UPSTREAM_TREE/$assets"
        cmp -s "$SRC/$assets/$file" "$UPSTREAM_TREE/$assets/$file" ||
            cp -p "$SRC/$assets/$file" "$UPSTREAM_TREE/$assets/"
    done
    create_generated_sources "$UPSTREAM_TREE"
    (cd "$UPSTREAM_TREE" && SOURCE_DATE_EPOCH=0 PYTHONUNBUFFERED=1 PLATFORMIO_WORKSPACE_DIR="$UPSTREAM_WORKSPACE" \
        "$PIO" run -e display-sim)
}

do_test() {
    local upstream="" ref="" workspace="$WORKSPACE" target=fork extra=()
    while [[ $# -gt 0 ]]; do
        case "$1" in
        --upstream)
            upstream=1
            if [[ -n "${2:-}" && "$2" != -* ]]; then
                ref="$2"
                shift
            fi
            ;;
        --)
            shift
            extra=("$@")
            break
            ;;
        *) die "unknown option for test: $1" ;;
        esac
        shift
    done
    require_no_own_sim
    [[ -x "$PIO" ]] || die "not set up yet: fork/scripts/sim.sh setup"
    ensure_test_packages
    if [[ -n "$upstream" ]]; then
        [[ "$SIM_ENV" == display-sim ]] || die "--upstream has no wide display"
        mkdir -p "$WORKSPACE"
        exec 8>>"$WORKSPACE/build.lock" # the same lock as do_build: both copy this checkout and may build its web UI
        flock 8
        build_upstream "$ref"
        exec 8>&-
        workspace="$UPSTREAM_WORKSPACE"
        target=upstream
    else
        do_build
    fi
    take_sim "$WAIT_DEFAULT"
    # The simulator gets the port only while this holds the lock (file descriptor 9, kept through exec). run_suite.py
    # finds it in the workspace and runs it in a new folder under TMPDIR: inside this checkout's workspace, so that
    # status and stop know it as this checkout's.
    mkdir -p "$TEST_TMP"
    exec env PLATFORMIO_WORKSPACE_DIR="$workspace" TMPDIR="$TEST_TMP" GM_SIM_ENV="$SIM_ENV" \
        "$VENV/bin/python" "$ROOT/fork/scripts/sim_tests/run_suite.py" --target "$target" "${extra[@]}"
}

do_status() {
    local pid state root
    if [[ -n "$(running_pids)" ]]; then
        say "running: $(describe_running)"
        say "web UI on $URL"
    else
        say "not running"
    fi
    while IFS=$'\t' read -r pid state root; do
        say "queued: $state, pid $pid, checkout $root"
    done < <(queued_runs)
}

do_stop() {
    local force="" pid state root pids=() tree=()
    case "${1:-}" in
    "") ;;
    --force) force=1 ;;
    *) die "usage: fork/scripts/sim.sh stop [--force]" ;;
    esac
    # A run of this checkout that is still building or waiting would start the simulator later, so cancel it first.
    while IFS=$'\t' read -r pid state root; do
        [[ "$root" == "$ROOT" ]] || continue
        # The run and everything it started, so that no build goes on writing to the workspace. Where the run leads a
        # process group, signalling the group also reaches what it starts just now.
        mapfile -t tree < <(process_tree "$pid")
        if [[ "$(ps -o pgid= -p "$pid" | tr -d ' ')" == "$pid" ]]; then kill -- "-$pid" 2>/dev/null || true; fi
        end_processes "${tree[@]}"
        say "cancelled this checkout's queued run (pid $pid, $state)"
    done < <(queued_runs)

    if [[ -n "$force" ]]; then
        mapfile -t pids < <(running_pids)
    else
        mapfile -t pids < <(own_running_pids)
    fi
    if [[ ${#pids[@]} -eq 0 ]]; then
        if [[ -n "$(running_pids)" ]]; then
            say "left running, it is another checkout's: $(describe_running)"
            say "to stop it anyway, if no session needs it: fork/scripts/sim.sh stop --force"
        else
            say "not running"
        fi
        return
    fi
    end_processes "${pids[@]}"
    say "stopped"
}

do_reset() {
    local pid
    # A queued run would start in the middle of the deletion.
    ! own_run_queued || die "this checkout has a run or shot queued; fork/scripts/sim.sh stop cancels it"
    for pid in $(running_pids); do
        [[ "$(readlink "/proc/$pid/cwd")" == "$ROOT" ]] && die "the simulator runs from this checkout; stop it first"
    done
    rm -rf "$ROOT/sim_data"
    say "deleted $ROOT/sim_data"
}

# --- BlackPill sim (Renode) -------------------------------------------------------------------------------------------
stm32_pids() { pgrep -f "$STM32_PATTERN" || true; }

# One line for each Renode: a stm32 run's names its run folder; renode-test's runs from its Python, whose folder is the
# test run's results folder. $1: the pattern to list (default: every Renode).
describe_stm32() {
    local pid folder
    for pid in $(pgrep -f "${1:-$RENODE_PATTERN}" || true); do
        if folder="$(tr '\0' ' ' <"/proc/$pid/cmdline" 2>/dev/null | grep -o '/[^ ]*/stm32-runs/[^ /]*')"; then
            echo "pid $pid, stm32 run, run folder $folder"
        else
            folder="$(checkout_of "$(ps -o ppid= -p "$pid" | tr -d ' ')")"
            echo "pid $pid, stm32 test, results folder $folder"
        fi
    done
}

do_stm32_setup() {
    if [[ ! -x "$RENODE_DIR/renode" ]]; then
        local dl="$HOME/.cache/gm-sim/downloads/$RENODE_TARBALL" tmp
        mkdir -p "$(dirname "$dl")" "$(dirname "$RENODE_DIR")"
        if [[ ! -f "$dl" ]] || ! echo "$RENODE_SHA256  $dl" | sha256sum -c --status; then
            say "downloading Renode $RENODE_VERSION (73 MB)"
            curl -fsSL --proto '=https' --proto-redir '=https' -o "$dl.part" "$RENODE_URL"
            mv "$dl.part" "$dl"
            echo "$RENODE_SHA256  $dl" | sha256sum -c --status || die "wrong checksum for $dl; delete it and try again"
        fi
        say "unpacking Renode into $RENODE_DIR"
        tmp="$(mktemp -d "$(dirname "$RENODE_DIR")/.renode-XXXXXX")"
        tar xzf "$dl" -C "$tmp"
        mv "$tmp/renode_$RENODE_VERSION-portable" "$RENODE_DIR"
        rmdir "$tmp"
    fi
    if [[ ! -x "$RENODE_VENV/bin/robot" ]]; then
        # Ubuntu's own Python makes a venv only with python3-venv, which brings ensurepip; others have it built in.
        python3 -c 'import ensurepip' 2>/dev/null || die "python3-venv is missing: fork/scripts/sim.sh setup"
        say "installing the Python packages for renode-test in $RENODE_VENV"
        python3 -m venv "$RENODE_VENV"
        "$RENODE_VENV/bin/pip" install -q -r "$RENODE_DIR/tests/requirements.txt"
    fi
    say "ready: $("$RENODE_DIR/renode" --version | head -1), Robot Framework" \
        "$("$RENODE_VENV/bin/python" -c 'import robot; print(robot.__version__)')"
}

# A checkout on the Windows disk builds its STM32 images on Windows, like the web UI: Linux git cannot read a worktree
# made by Windows git, so a WSL build would stamp an empty version, and the version matters once the module's own code
# updates the simulated controller (SQ-07 stage 5, not built yet). Windows PlatformIO also has the ARM toolchain
# already. Any other checkout (plain Linux, such as CI, or WSL's own disk) has a git that reads it, and builds with this
# machine's PlatformIO.
windows_build() {
    [[ "$ROOT" == /mnt/* ]] || return 1
    [[ -x "$GIT_BASH" ]] || die "the STM32 images are built on Windows: build them in Git Bash, then pass --no-build"
}

# This machine's PlatformIO, run in the checkout: the venv that fork/scripts/sim.sh setup makes, else the Python on PATH (the
# CI job installs PlatformIO there).
native_pio() {
    local pio=(python3 -m platformio)
    [[ -x "$PIO" ]] && pio=("$PIO")
    (cd "$ROOT" && PYTHONUTF8=1 "${pio[@]}" "$@")
}

stm32_build_failed() {
    tail -30 "$2" >&2
    die "$1 failed; full output in $(shown_path "$2")"
}

do_stm32_build() {
    local log="$WORKSPACE/stm32-build.log"
    mkdir -p "$WORKSPACE"
    if windows_build; then
        say "building ${STM32_ENVS[*]} with Windows PlatformIO (full output: $(shown_path "$log"))"
        in_git_bash "python -m platformio run -e ${STM32_ENVS[0]} -e ${STM32_ENVS[1]}" >"$log" 2>&1 ||
            stm32_build_failed "the STM32 build" "$log"
    else
        say "building ${STM32_ENVS[*]} with this machine's PlatformIO (full output: $log)"
        native_pio run -e "${STM32_ENVS[0]}" -e "${STM32_ENVS[1]}" >"$log" 2>&1 ||
            stm32_build_failed "the STM32 build" "$log"
    fi
    grep -E '^slot\.bin: |  SUCCESS  ' "$log" | sed 's/^/  /'
}

do_stm32_build_faulttest() {
    local log="$WORKSPACE/stm32-build-faulttest.log"
    mkdir -p "$WORKSPACE"
    say "building the test-fault slot A image ($STM32_FAULTTEST_FLAGS) into $(shown_path "$STM32_FAULTTEST_DIR")"
    if windows_build; then
        "$GIT_BASH" -lc "cd '$(wslpath -m "$ROOT")' && PYTHONUTF8=1 PLATFORMIO_BUILD_DIR='$(wslpath -m "$STM32_FAULTTEST_DIR")' \
            PLATFORMIO_BUILD_FLAGS='$STM32_FAULTTEST_FLAGS' python -m platformio run -e $STM32_FAULTTEST_ENV" >"$log" 2>&1 ||
            stm32_build_failed "the test-fault build" "$log"
    else
        PLATFORMIO_BUILD_DIR="$STM32_FAULTTEST_DIR" PLATFORMIO_BUILD_FLAGS="$STM32_FAULTTEST_FLAGS" \
            native_pio run -e "$STM32_FAULTTEST_ENV" >"$log" 2>&1 || stm32_build_failed "the test-fault build" "$log"
    fi
    grep -E '^slot\.bin: |  SUCCESS  ' "$log" | sed 's/^/  /'
}

do_stm32_run() {
    local build=1 args=() out
    while [[ $# -gt 0 ]]; do
        case "$1" in
        --no-build) build="" && shift ;;
        --for | --heat | --monitor)
            [[ $# -ge 2 ]] || die "$1 needs a value"
            args+=("$1" "$2") && shift 2
            ;;
        *) die "unknown option for stm32 run: $1" ;;
        esac
    done
    [[ -z "$(stm32_pids)" ]] ||
        die "a BlackPill sim is already running ($(describe_stm32 "$STM32_PATTERN" | head -1)); stop it first: fork/scripts/sim.sh stm32 stop"
    note_other_renodes
    [[ -x "$RENODE_DIR/renode" && -x "$RENODE_VENV/bin/robot" ]] || do_stm32_setup
    [[ -n "$build" ]] && do_stm32_build
    out="$WORKSPACE/stm32-runs/$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$out"
    ln -sfn "$out" "$WORKSPACE/stm32-runs/latest"
    say "run folder: $(shown_path "$out")"
    exec env RENODE="$RENODE_DIR/renode" OUT="$out" bash "$ROOT/fork/sim-stm32/run.sh" "${args[@]}"
}

do_stm32_test() {
    local build=1 files=() jobs=1 out slow="" shard="" tags=()
    while [[ $# -gt 0 ]]; do
        case "$1" in
        --no-build) build="" ;;
        --slow) slow=1 ;;
        --shard)
            [[ "${2:-}" =~ ^[1-9][0-9]*/[1-9][0-9]*$ ]] || die "--shard needs N/M, such as 1/2"
            shard="$2" && shift
            ;;
        --jobs)
            [[ "${2:-}" =~ ^[1-9][0-9]*$ ]] || die "--jobs needs a number of Robot files to run at once"
            jobs="$2" && shift
            ;;
        -*) die "unknown option for stm32 test: $1" ;;
        *) files+=("$(realpath "$1")") ;;
        esac
        shift
    done
    # Without named files: all of them (or CI's shard), longest first, because renode-test starts the files in the order
    # given and a long file started last would leave the other jobs idle while it finishes. The slow tests stay out of
    # that default run; a file named on purpose runs whole, so that naming a slow file never passes with nothing run.
    if [[ ${#files[@]} -eq 0 ]]; then
        local n=1 m=1
        [[ -z "$shard" ]] || { n=${shard%/*} && m=${shard#*/}; }
        # shard_robot.py refuses an empty shard, which would otherwise mean every file.
        mapfile -t files < <(python3 "$ROOT/fork/scripts/ci/shard_robot.py" "$n" "$m" | sed "s#^#$ROOT/#")
        [[ ${#files[@]} -gt 0 ]] || die "no Robot files for shard $n of $m"
        [[ -n "$shard" ]] && say "shard $shard: $(printf '%s ' "${files[@]##*/}")"
        [[ -n "$slow" ]] || tags=(--exclude slow)
    elif [[ -n "$shard" ]]; then
        die "--shard picks the files itself: name no Robot file with it"
    fi
    [[ -x "$RENODE_DIR/renode" && -x "$RENODE_VENV/bin/robot" ]] || do_stm32_setup
    note_other_renodes
    if [[ -n "$build" ]]; then
        say "$(date +%T) building the BlackPill images"
        do_stm32_build
        do_stm32_build_faulttest
        say "$(date +%T) build done"
    fi
    out="$WORKSPACE/stm32-tests/$(date +%Y%m%d-%H%M%S)"
    # logs/ up front: Renode's test set-up creates it at every test, and two Robot files that start at once under --jobs
    # race to create it, which fails one of them with FileExistsError before it runs a step (#245).
    mkdir -p "$out/logs"
    ln -sfn "$out" "$WORKSPACE/stm32-tests/latest"
    # The tests include the same machine set-up (images, models, log hooks) that stm32 run uses.
    env RENODE="$RENODE_DIR/renode" OUT="$out" bash "$ROOT/fork/sim-stm32/run.sh" --setup-only >/dev/null
    # And the same with the test-fault image in slot A, if there is one (fault_traps.robot fails without it).
    local faulttest=()
    if [[ -f "$STM32_FAULTTEST_DIR/$STM32_FAULTTEST_ENV/slot.bin" ]]; then
        mkdir -p "$out/faulttest"
        env RENODE="$RENODE_DIR/renode" OUT="$out/faulttest" APP_BUILD_DIR="$STM32_FAULTTEST_DIR" APP_ENV="$STM32_FAULTTEST_ENV" \
            bash "$ROOT/fork/sim-stm32/run.sh" --setup-only >/dev/null
        faulttest=(--variable "SETUP_FAULTTEST:$out/faulttest/setup.resc")
    fi
    say "results folder: $(shown_path "$out")"
    cd "$out"
    # No snapshot of a failed test: saving the simulated machine can fail with a serialization error, which then buries
    # the real failure.
    # Own process group (setsid), so that a stuck run can be stopped with all its Renode children. The wait loop prints a
    # heartbeat: a test that hangs shows as a heartbeat whose figures stop moving, with the files it runs named (T-97).
    local interval="${GM_STM32_HEARTBEAT:-60}" limit="${GM_STM32_TEST_LIMIT:-0}" started=$SECONDS next pid status=0
    [[ "$interval" =~ ^[1-9][0-9]*$ && "$limit" =~ ^[0-9]+$ ]] || die "GM_STM32_HEARTBEAT and GM_STM32_TEST_LIMIT are whole seconds"
    say "$(date +%T) running ${#files[@]} Robot file(s), $jobs at once"
    env PATH="$RENODE_VENV/bin:$PATH" setsid "$RENODE_DIR/renode-test" --variable "SETUP:$out/setup.resc" "${faulttest[@]}" \
        --variable CREATE_SNAPSHOT_ON_FAIL:False "${tags[@]}" --jobs "$jobs" "${files[@]}" &
    pid=$!
    trap 'kill -TERM -- -"$pid" 2>/dev/null || true' INT TERM
    next=$interval
    while kill -0 "$pid" 2>/dev/null; do
        sleep 1
        ((SECONDS - started >= next)) || continue
        stm32_test_progress "$out" "$((SECONDS - started))"
        next=$((next + interval))
        if ((limit > 0 && SECONDS - started >= limit)); then
            say "no result after $limit s: stopping the tests (GM_STM32_TEST_LIMIT)"
            kill -TERM -- -"$pid" 2>/dev/null || true
            sleep 10
            kill -KILL -- -"$pid" 2>/dev/null || true
            wait "$pid" 2>/dev/null || true
            exit 124
        fi
    done
    wait "$pid" || status=$?
    say "$(date +%T) the tests ended after $((SECONDS - started)) s with status $status"
    exit "$status"
}

# One heartbeat line of a test run: the Robot files that run (with the CPU time of each process) and how long ago the
# results folder $1 last changed. $2: seconds since the start.
stm32_test_progress() {
    local running newest age
    running=$(ps -eo time=,args= | awk '/\.robot/ && !/awk/ { if (match($0, /[^ \/]+\.robot/)) print $1 " " substr($0, RSTART, RLENGTH) }' |
        sort -u | tr '\n' ';')
    newest=$(find "$1" -type f -printf '%T@ %P\n' 2>/dev/null | sort -n | tail -n 1)
    age=$(($(date +%s) - ${newest%%.*}))
    say "$(date +%T) $2 s: running (CPU time, file): ${running:-none}; newest output ${newest#* } ${age} s ago"
}

# Other Renodes do not change a result, which counts virtual time, but they slow this one down.
note_other_renodes() {
    local line
    while read -r line; do say "note: another Renode runs, which slows this one: $line"; done < <(describe_stm32)
}

do_stm32_status() {
    local line found=""
    while read -r line; do
        say "Renode running: $line"
        found=1
    done < <(describe_stm32)
    [[ -n "$found" ]] || say "BlackPill sim not running"
}

do_stm32_stop() {
    if [[ -z "$(stm32_pids)" ]]; then
        say "BlackPill sim not running"
        return
    fi
    pkill -f "$STM32_PATTERN"
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        [[ -z "$(stm32_pids)" ]] && break
        sleep 0.5
    done
    [[ -z "$(stm32_pids)" ]] || pkill -9 -f "$STM32_PATTERN"
    say "BlackPill sim stopped"
}

do_stm32() {
    local sub="${1:-}"
    [[ $# -gt 0 ]] && shift
    case "$sub" in
    setup) do_stm32_setup ;;
    build) do_stm32_build ;;
    run) do_stm32_run "$@" ;;
    test) do_stm32_test "$@" ;;
    status) do_stm32_status ;;
    stop) do_stm32_stop ;;
    *) usage ;;
    esac
}

usage() { awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "${BASH_SOURCE[0]}"; }

if [[ "${1:-}" == --wide || "${1:-}" == --panel ]]; then
    [[ "$1" == --wide ]] && SIM_ENV="display-sim-wide" || SIM_ENV="display-sim-wide-panel"
    PROG="$WORKSPACE/build/$SIM_ENV/program"
    shift
fi
cmd="${1:-}"
[[ $# -gt 0 ]] && shift
case "$cmd" in
setup) do_setup ;;
build) do_build ;;
run) do_run "$@" ;;
shot) do_shot "$@" ;;
status) do_status ;;
stop) do_stop "$@" ;;
test) do_test "$@" ;;
wait) do_wait "$@" ;;
webui) do_webui ;;
reset) do_reset ;;
stm32) do_stm32 "$@" ;;
*) usage ;;
esac
