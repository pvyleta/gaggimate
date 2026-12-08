#!/usr/bin/env bash
# Desktop simulator of the display firmware (upstream's display-sim, sim/README.md) in WSL2, for any checkout (SQ-07).
#
# Runs from Git Bash (what agents use), from PowerShell as `bash scripts/sim.sh ...` (that `bash` is WSL's), or in an
# Ubuntu terminal. The code is read straight from the Windows checkout. Build output goes to ~/.cache/gm-sim/ inside
# WSL, one folder per checkout, so Windows and WSL builds never share a .pio folder. Simulator state (settings,
# profiles, shot history) stays in the checkout's sim_data/ (git-ignored).
#
#   scripts/sim.sh setup                 one-time: Ubuntu packages and PlatformIO (safe to run again)
#   scripts/sim.sh build                 build display-sim; rebuilds the web UI bundle first if web/ is newer
#   scripts/sim.sh run [--headless] [--ap] [--sd]
#                                        build, then run until stopped; web UI on http://localhost:8080/
#                                        --headless: no window   --ap: start without Wi-Fi credentials (setup wizard)
#                                        --sd: simulate an SD card (sim_data/sdcard)
#   scripts/sim.sh shot FILE [MS]        build, render MS ms (default 4000) without a window, save the screen to FILE
#                                        (.png, or .bmp), then exit
#   scripts/sim.sh status                show whether a simulator runs, and from which checkout
#   scripts/sim.sh stop                  stop the running simulator, whichever checkout started it
#   scripts/sim.sh webui                 rebuild the web UI bundle now
#   scripts/sim.sh reset                 delete this checkout's sim_data/
#
# Only one simulator runs at a time: every one listens on port 8080.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SIM_PATTERN='^/[^ ]*/gm-sim/[^ ]*/build/display-sim/program'
PORT=8080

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

do_webui() {
    # The web UI is built on Windows: web/node_modules holds Windows binaries, and npm ci in WSL would replace them.
    [[ "$ROOT" == /mnt/* && -x "$GIT_BASH" ]] ||
        die "build the web UI on Windows first, in Git Bash: scripts/build_webui.sh"
    say "building the web UI bundle (Windows, Git Bash)"
    "$GIT_BASH" -lc "cd '$(wslpath -m "$ROOT")' && PYTHONUTF8=1 scripts/build_webui.sh"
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
    say "starting; web UI on http://localhost:$PORT/ (stop: Ctrl+C, close the window, or scripts/sim.sh stop)"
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
        say "web UI on http://localhost:$PORT/"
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
*) sed -n '2,22p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//' ;;
esac
