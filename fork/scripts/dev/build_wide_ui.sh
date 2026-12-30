#!/usr/bin/env bash
# Generates the wide display's UI code (fork/ui-wide/eez/) from its EEZ Studio project, fork/ui-wide/gaggimate-wide.eez-project
# (ADR 47). Run it after every change to the project, and commit the project and the generated code together.
#
#   bash fork/scripts/dev/build_wide_ui.sh
#
# Needs EEZ Studio 0.29.0 (fork/docs/development/environment.md). The script looks for it in $EEZ_STUDIO, then in the
# usual install folders. Without a display (Linux, CI) it runs under xvfb-run, as EEZ Studio needs an X server even to build.
#
# EEZ Studio's command-line build does not write the font sources; the wide project uses upstream's one font, so the
# script copies upstream's generated font file. It then formats the generated code with clang-format, as upstream's is.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
PROJECT="$ROOT/fork/ui-wide/gaggimate-wide.eez-project"
OUT="$ROOT/fork/ui-wide/eez"
UPSTREAM_FONTS="$ROOT/src/display/ui/default/eez/fonts"

find_eez() {
    if [[ -n "${EEZ_STUDIO:-}" ]]; then
        echo "$EEZ_STUDIO"
        return
    fi
    local candidate
    for candidate in \
        "/c/Program Files/EEZ Studio/EEZ Studio.exe" \
        "$HOME/AppData/Local/Programs/eezstudio/EEZ Studio.exe" \
        "$HOME/.local/opt/eez-studio/EEZ Studio" \
        "/opt/EEZ Studio/eezstudio"; do
        if [[ -x "$candidate" ]]; then
            echo "$candidate"
            return
        fi
    done
    echo "build_wide_ui.sh: EEZ Studio not found; set EEZ_STUDIO to its program" >&2
    exit 1
}

# Checked first, so that a missing clang-format does not leave eez/ regenerated but unformatted.
CLANG_FORMAT="${CLANG_FORMAT:-clang-format}"
if ! "$CLANG_FORMAT" --version | grep -q "version 20\.1\.8"; then
    echo "build_wide_ui.sh: needs clang-format 20.1.8 (AGENTS.md)" >&2
    exit 1
fi

EEZ="$(find_eez)"
args=("--build-project" "$PROJECT")
if [[ "$(uname -s)" == Linux ]]; then
    # Electron refuses to run as root with its sandbox on; the build reads and writes only this checkout.
    args=("--no-sandbox" "${args[@]}")
fi

log="$(mktemp)"
trap 'rm -f "$log"' EXIT
if [[ "$(uname -s)" == Linux && -z "${DISPLAY:-}" ]]; then
    xvfb-run -a "$EEZ" "${args[@]}" >"$log" 2>&1 || true
else
    "$EEZ" "${args[@]}" >"$log" 2>&1 || true
fi
if ! grep -q "Build successfully finished" "$log"; then
    grep -v '^\[' "$log" >&2 || true
    echo "build_wide_ui.sh: EEZ Studio's build failed" >&2
    exit 1
fi

mkdir -p "$OUT/fonts"
cp "$UPSTREAM_FONTS"/*.c "$OUT/fonts/"

find "$OUT" \( -name '*.c' -o -name '*.h' -o -name '*.cpp' \) -print0 | xargs -0 "$CLANG_FORMAT" -i
echo "build_wide_ui.sh: generated $OUT"
