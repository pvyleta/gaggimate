#!/usr/bin/env bash
# Desktop simulators in WSL2, for any checkout (SQ-07): the display firmware (upstream's display-sim, sim/README.md) and
# the BlackPill controller (the real bootloader and slot A image in Renode, sim-stm32/README.md).
#
# Runs from Git Bash (what agents use), from PowerShell as `bash scripts/sim.sh ...` (that `bash` is WSL's), or in an
# Ubuntu terminal. The code is read straight from the Windows checkout. Build output goes to ~/.cache/gm-sim/ inside
# WSL, one folder per checkout, so Windows and WSL builds never share a .pio folder. Simulator state (settings,
# profiles, shot history) stays in the checkout's sim_data/ (git-ignored).
#
#   scripts/sim.sh setup                 one-time: Ubuntu packages and PlatformIO (safe to run again)
#   scripts/sim.sh build                 build display-sim; rebuilds the web UI bundle first if web/ is newer
#   scripts/sim.sh run [--headless] [--ap] [--sd]
#                                        build, then run until stopped; web UI on http://127.0.0.1:8080/
#                                        --headless: no window   --ap: start without Wi-Fi credentials (setup wizard)
#                                        --sd: simulate an SD card (sim_data/sdcard)
#   scripts/sim.sh shot FILE [MS]        build, render MS ms (default 4000) without a window, save the screen to FILE
#                                        (.png, or .bmp), then exit
#   scripts/sim.sh status                show whether a simulator runs, and from which checkout
#   scripts/sim.sh stop                  stop the running simulator, whichever checkout started it
#   scripts/sim.sh webui                 rebuild the web UI bundle now
#   scripts/sim.sh reset                 delete this checkout's sim_data/
#
# Only one display simulator runs at a time: every one listens on port 8080.
#
# BlackPill sim (Renode 1.17.1 in WSL2; the images are built on Windows, so they carry the real version):
#   scripts/sim.sh stm32 setup           one-time: Renode 1.17.1 (Linux portable, checksum-pinned) in ~/.local/opt and a
#                                        Python venv for its Robot tests (safe to run again; run and test do it too)
#   scripts/sim.sh stm32 build           build env:stm32-bootloader and env:controller-stm32-blackpill-a on Windows
#   scripts/sim.sh stm32 run [--for SECONDS] [--j1 PORT] [--monitor PORT] [--no-build]
#                                        build, then boot both images and print the controller log; runs until stopped,
#                                        or for SECONDS of virtual time. --j1: J1 on a TCP socket. --monitor: Renode's
#                                        monitor on a telnet port. Run folders: ~/.cache/gm-sim/<checkout>/stm32-runs/
#   scripts/sim.sh stm32 test [--no-build] [ROBOT FILE...]
#                                        build, then run the Robot tests in sim-stm32/tests/ (default: all) with
#                                        renode-test; exits non-zero if one fails. Also builds a test-fault slot A image
#                                        into .pio/build-faulttest for fault_traps.robot
#   scripts/sim.sh stm32 status          show whether a BlackPill sim runs, and from which checkout
#   scripts/sim.sh stm32 stop            stop it, whichever checkout started it
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SIM_PATTERN='^/[^ ]*/gm-sim/[^ ]*/build/display-sim/program'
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

# --- Windows side (Git Bash): hand everything to WSL ----------------------------------------------------------------
if ! in_wsl; then
    case "$(uname -s)" in
    MINGW* | MSYS*) ;;
    *) die "run this from Git Bash, PowerShell (bash scripts/sim.sh) or an Ubuntu terminal" ;;
    esac
    command -v wsl.exe >/dev/null || die "WSL is not installed (PowerShell as administrator: wsl --install)"
    win_root="$(cd "$ROOT" && pwd -W)"  # C:/Users/...
    drive="$(printf %s "${win_root:0:1}" | tr '[:upper:]' '[:lower:]')"
    wsl_script="/mnt/$drive${win_root:2}/scripts/sim.sh"
    distro=()
    [[ -n "${GM_SIM_DISTRO:-}" ]] && distro=(-d "$GM_SIM_DISTRO")
    # -e runs bash directly; without it wsl.exe hands the line to a login shell, which expands $ and quotes again.
    exec env MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*' wsl.exe "${distro[@]}" --cd "$(pwd -W)" -e bash "$wsl_script" "$@"
fi

# --- Linux side (WSL) -------------------------------------------------------------------------------------------------
CHECKOUT_ID="$(basename "$ROOT")-$(printf %s "$ROOT" | md5sum | cut -c1-6)"
WORKSPACE="$HOME/.cache/gm-sim/$CHECKOUT_ID"
VENV="$HOME/.venvs/pio"
PIO="$VENV/bin/pio"
PROG="$WORKSPACE/build/display-sim/program"
WEB_UI_BIN="$ROOT/src/display/webassets/web_ui.bin"
GIT_BASH="/mnt/c/Program Files/Git/bin/bash.exe"
PACKAGES=(build-essential libsdl2-dev python3-venv python3-pil)

# BlackPill sim. The portable build bundles .NET and runs with invariant globalization, so it needs no Ubuntu packages
# beyond the ones above (checked on Ubuntu 26.04, 2026-12-08). The checksum is the one GitHub lists for the asset.
RENODE_VERSION=1.17.1
RENODE_TARBALL="renode-$RENODE_VERSION.linux-portable.tar.gz"
RENODE_URL="https://github.com/renode/renode/releases/download/v$RENODE_VERSION/$RENODE_TARBALL"
RENODE_SHA256=ac94177678f0ad8f76f0a95bb1b8ad666b448d9a71545b1a06c80b3a847f8d9c
RENODE_DIR="$HOME/.local/opt/renode_$RENODE_VERSION-portable"
RENODE_VENV="$HOME/.venvs/renode"
STM32_ENVS=(stm32-bootloader controller-stm32-blackpill-a)
# The test-fault slot A image for sim-stm32/tests/fault_traps.robot: a build folder of its own, so that it never replaces the
# normal image the other tests boot. Fault 3 ten seconds after boot; each test writes the kind it wants into the image's RAM.
STM32_FAULTTEST_DIR="$ROOT/.pio/build-faulttest"
STM32_FAULTTEST_FLAGS="-DGM_STM32_TEST_FAULT=3 -DGM_STM32_TEST_FAULT_DELAY_MS=10000"
STM32_PATTERN="^$RENODE_DIR/renode --disable-gui .*/gm-sim/[^ ]*/stm32-runs/"

running_pids() { pgrep -f "$SIM_PATTERN" || true; }

describe_running() {
    local pid
    for pid in $(running_pids); do
        echo "pid $pid, checkout $(readlink "/proc/$pid/cwd" 2>/dev/null || echo '?')"
    done
}

require_free_port() {
    if [[ -n "$(running_pids)" ]]; then
        die "a simulator is already running ($(describe_running | head -1)); stop it first: scripts/sim.sh stop"
    fi
    if ss -Hltn "sport = :$PORT" | grep -q .; then
        die "port $PORT is taken by another program"
    fi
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
    say "ready: $("$PIO" --version), $(gcc --version | head -1), SDL $(sdl2-config --version)"
}

webui_stale() {
    [[ -f "$WEB_UI_BIN" ]] || return 0
    [[ -n "$(find "$ROOT/web" -path "$ROOT/web/node_modules" -prune -o -path "$ROOT/web/dist" -prune -o \
        -type f -newer "$WEB_UI_BIN" -print -quit)" ]]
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

do_build() {
    [[ -x "$PIO" ]] || die "not set up yet: scripts/sim.sh setup"
    if webui_stale; then do_webui; fi
    # Linux git cannot read a worktree made by Windows git, so the build prints "not a git repository" and stamps an
    # empty version. Harmless here: the simulator's update code is a stub.
    (cd "$ROOT" && PLATFORMIO_WORKSPACE_DIR="$WORKSPACE" "$PIO" run -e display-sim)
}

do_run() {
    local headless="" args=()
    for a in "$@"; do
        case "$a" in
        --headless) headless=1 ;;
        --ap) args+=(--ap) ;;
        --sd) export GAGGIMATE_SIM_SD=1 ;;
        *) die "unknown option for run: $a" ;;
        esac
    done
    require_free_port
    do_build
    [[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] || headless=1
    [[ -n "$headless" ]] && export SDL_VIDEODRIVER=offscreen
    say "starting; web UI on $URL (stop: Ctrl+C, close the window, or scripts/sim.sh stop)"
    cd "$ROOT"
    exec "$PROG" "${args[@]}"
}

do_shot() {
    local out="${1:-}" ms="${2:-4000}"
    [[ -n "$out" ]] || die "usage: scripts/sim.sh shot FILE.png [MS]"
    [[ "$ms" =~ ^[0-9]+$ ]] || die "MS must be a number of milliseconds"
    require_free_port
    do_build
    local bmp="/tmp/gm-sim-shot-$$.bmp" log="/tmp/gm-sim-shot-$$.log"
    if ! (cd "$ROOT" && SDL_VIDEODRIVER=offscreen "$PROG" --screenshot "$bmp" "$ms" >"$log" 2>&1) || [[ ! -f "$bmp" ]]; then
        tail -20 "$log" >&2
        die "the simulator wrote no screenshot"
    fi
    rm -f "$log"
    case "$out" in
    *.bmp) mv "$bmp" "$out" ;;
    *) python3 -c 'import sys; from PIL import Image; Image.open(sys.argv[1]).save(sys.argv[2])' "$bmp" "$out" &&
        rm -f "$bmp" ;;
    esac
    say "screenshot saved: $out"
}

do_status() {
    if [[ -n "$(running_pids)" ]]; then
        say "running: $(describe_running)"
        say "web UI on $URL"
    else
        say "not running"
    fi
}

do_stop() {
    if [[ -z "$(running_pids)" ]]; then
        say "not running"
        return
    fi
    pkill -f "$SIM_PATTERN"
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        [[ -z "$(running_pids)" ]] && break
        sleep 0.5
    done
    [[ -z "$(running_pids)" ]] || pkill -9 -f "$SIM_PATTERN"
    say "stopped"
}

do_reset() {
    local pid
    for pid in $(running_pids); do
        [[ "$(readlink "/proc/$pid/cwd")" == "$ROOT" ]] && die "the simulator runs from this checkout; stop it first"
    done
    rm -rf "$ROOT/sim_data"
    say "deleted $ROOT/sim_data"
}

# --- BlackPill sim (Renode) -------------------------------------------------------------------------------------------
stm32_pids() { pgrep -f "$STM32_PATTERN" || true; }

describe_stm32() {
    local pid
    for pid in $(stm32_pids); do
        echo "pid $pid, run folder $(tr '\0' ' ' <"/proc/$pid/cmdline" 2>/dev/null | grep -o '/[^ ]*/stm32-runs/[^ /]*' || echo '?')"
    done
}

do_stm32_setup() {
    if [[ ! -x "$RENODE_DIR/renode" ]]; then
        local dl="$HOME/.cache/gm-sim/downloads/$RENODE_TARBALL" tmp
        mkdir -p "$(dirname "$dl")" "$(dirname "$RENODE_DIR")"
        if [[ ! -f "$dl" ]] || ! echo "$RENODE_SHA256  $dl" | sha256sum -c --status; then
            say "downloading Renode $RENODE_VERSION (73 MB)"
            curl -fsSL -o "$dl.part" "$RENODE_URL"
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
        dpkg -s python3-venv >/dev/null 2>&1 || die "python3-venv is missing: scripts/sim.sh setup"
        say "installing the Python packages for renode-test in $RENODE_VENV"
        python3 -m venv "$RENODE_VENV"
        "$RENODE_VENV/bin/pip" install -q -r "$RENODE_DIR/tests/requirements.txt"
    fi
    say "ready: $("$RENODE_DIR/renode" --version | head -1), Robot Framework" \
        "$("$RENODE_VENV/bin/python" -c 'import robot; print(robot.__version__)')"
}

do_stm32_build() {
    # Built on Windows, like the web UI: Linux git cannot read a worktree made by Windows git, so a WSL build would stamp
    # an empty version, and the version matters once the module updates the simulated controller (stage 5). Windows
    # PlatformIO also has the ARM toolchain already.
    [[ "$ROOT" == /mnt/* && -x "$GIT_BASH" ]] ||
        die "the STM32 images are built on Windows: build them in Git Bash, then pass --no-build"
    local log="$WORKSPACE/stm32-build.log"
    mkdir -p "$WORKSPACE"
    say "building ${STM32_ENVS[*]} with Windows PlatformIO (full output: $(wslpath -w "$log"))"
    if ! in_git_bash "python -m platformio run -e ${STM32_ENVS[0]} -e ${STM32_ENVS[1]}" >"$log" 2>&1; then
        tail -30 "$log" >&2
        die "the STM32 build failed; full output in $(wslpath -w "$log")"
    fi
    grep -E '^slot\.bin: |  SUCCESS  ' "$log" | sed 's/^/  /'
}

do_stm32_build_faulttest() {
    local log="$WORKSPACE/stm32-build-faulttest.log"
    say "building the test-fault slot A image ($STM32_FAULTTEST_FLAGS) into $(wslpath -w "$STM32_FAULTTEST_DIR")"
    if ! "$GIT_BASH" -lc "cd '$(wslpath -m "$ROOT")' && PYTHONUTF8=1 PLATFORMIO_BUILD_DIR='$(wslpath -m "$STM32_FAULTTEST_DIR")' \
        PLATFORMIO_BUILD_FLAGS='$STM32_FAULTTEST_FLAGS' python -m platformio run -e ${STM32_ENVS[1]}" >"$log" 2>&1; then
        tail -30 "$log" >&2
        die "the test-fault build failed; full output in $(wslpath -w "$log")"
    fi
    grep -E '^slot\.bin: |  SUCCESS  ' "$log" | sed 's/^/  /'
}

do_stm32_run() {
    local build=1 args=() out
    while [[ $# -gt 0 ]]; do
        case "$1" in
        --no-build) build="" && shift ;;
        --for | --j1 | --monitor)
            [[ $# -ge 2 ]] || die "$1 needs a value"
            args+=("$1" "$2") && shift 2
            ;;
        *) die "unknown option for stm32 run: $1" ;;
        esac
    done
    [[ -z "$(stm32_pids)" ]] ||
        die "a BlackPill sim is already running ($(describe_stm32 | head -1)); stop it first: scripts/sim.sh stm32 stop"
    [[ -x "$RENODE_DIR/renode" && -x "$RENODE_VENV/bin/robot" ]] || do_stm32_setup
    [[ -n "$build" ]] && do_stm32_build
    out="$WORKSPACE/stm32-runs/$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$out"
    ln -sfn "$out" "$WORKSPACE/stm32-runs/latest"
    say "run folder from Windows: $(wslpath -w "$out")"
    exec env RENODE="$RENODE_DIR/renode" OUT="$out" bash "$ROOT/sim-stm32/run.sh" "${args[@]}"
}

do_stm32_test() {
    local build=1 files=() out
    for a in "$@"; do
        case "$a" in
        --no-build) build="" ;;
        -*) die "unknown option for stm32 test: $a" ;;
        *) files+=("$(realpath "$a")") ;;
        esac
    done
    [[ ${#files[@]} -gt 0 ]] || files=("$ROOT"/sim-stm32/tests/*.robot)
    [[ -x "$RENODE_DIR/renode" && -x "$RENODE_VENV/bin/robot" ]] || do_stm32_setup
    if [[ -n "$build" ]]; then
        do_stm32_build
        do_stm32_build_faulttest
    fi
    out="$WORKSPACE/stm32-tests/$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$out"
    ln -sfn "$out" "$WORKSPACE/stm32-tests/latest"
    # The tests include the same machine set-up (images, models, log hooks) that stm32 run uses.
    env RENODE="$RENODE_DIR/renode" OUT="$out" bash "$ROOT/sim-stm32/run.sh" --setup-only >/dev/null
    # And the same with the test-fault image in slot A, if there is one (fault_traps.robot fails without it).
    local faulttest=()
    if [[ -f "$STM32_FAULTTEST_DIR/${STM32_ENVS[1]}/slot.bin" ]]; then
        mkdir -p "$out/faulttest"
        env RENODE="$RENODE_DIR/renode" OUT="$out/faulttest" APP_BUILD_DIR="$STM32_FAULTTEST_DIR" \
            bash "$ROOT/sim-stm32/run.sh" --setup-only >/dev/null
        faulttest=(--variable "SETUP_FAULTTEST:$out/faulttest/setup.resc")
    fi
    say "results folder from Windows: $(wslpath -w "$out")"
    cd "$out"
    # No snapshot of a failed test: saving this machine failed with a serialization error (2026-12-08), which then
    # buried the real failure.
    exec env PATH="$RENODE_VENV/bin:$PATH" "$RENODE_DIR/renode-test" --variable "SETUP:$out/setup.resc" "${faulttest[@]}" \
        --variable CREATE_SNAPSHOT_ON_FAIL:False "${files[@]}"
}

do_stm32_status() {
    if [[ -n "$(stm32_pids)" ]]; then
        say "BlackPill sim running: $(describe_stm32)"
    else
        say "BlackPill sim not running"
    fi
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

cmd="${1:-}"
[[ $# -gt 0 ]] && shift
case "$cmd" in
setup) do_setup ;;
build) do_build ;;
run) do_run "$@" ;;
shot) do_shot "$@" ;;
status) do_status ;;
stop) do_stop ;;
webui) do_webui ;;
reset) do_reset ;;
stm32) do_stm32 "$@" ;;
*) usage ;;
esac
