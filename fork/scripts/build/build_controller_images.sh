#!/usr/bin/env bash
set -euo pipefail

# Builds the BlackPill's two slot builds and puts them where the module's build embeds them: the module carries the
# controller builds of its own commit and updates the controller at start (SQ-02 D10, T-31, firmware-update.md 13.12).
#
#   fork/scripts/build/build_controller_images.sh                       then
#   python -m platformio run -e display-headless-n16r8
#
# Like scripts/build_webui.sh: run it again whenever the controller's code changed, and build the module from the same tree.
# The module's build checks that the images carry its own version stamp and stops otherwise. Nothing is flashed.

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
cd "$ROOT"
export PYTHONUTF8=1
PYTHON="${PYTHON:-python}"
command -v "$PYTHON" >/dev/null 2>&1 || PYTHON=python3
OUT="src/display/controllerimages"

# A test-fault build (faults-and-watchdog.md section 11) or any other extra flag must never ride along into the module.
if [[ -n "${PLATFORMIO_BUILD_FLAGS:-}" ]]; then
    echo "build_controller_images: PLATFORMIO_BUILD_FLAGS is set ($PLATFORMIO_BUILD_FLAGS); unset it first" >&2
    exit 1
fi

# The generated files that a first build would create (T-66): PlatformIO wipes .pio/build at the run after the one that
# created them, and that would be the module's build, which follows this script.
"$PYTHON" fork/scripts/dev/prepare_checkout.py --quiet

# Both in one run, as a precaution: PlatformIO wipes .pio/build when a run starts and finds new source files, and a
# second run for slot B would then delete slot A's image before the copy below.
"$PYTHON" -m platformio run -e controller-stm32-blackpill-a -e controller-stm32-blackpill-b

mkdir -p "$OUT"
cp ".pio/build/controller-stm32-blackpill-a/firmware.bin" "$OUT/controller-a.bin"
cp ".pio/build/controller-stm32-blackpill-b/firmware.bin" "$OUT/controller-b.bin"
# Writes controller_images.h and controller_images_blob.S now, not during the module's build: PlatformIO wipes .pio/build
# when new source files appear under src/, and the module's image would be the build it wiped (embed_controller_images.py).
"$PYTHON" fork/scripts/build/embed_controller_images.py --dir "$OUT" --write
echo "Next: $PYTHON -m platformio run -e display-headless-n16r8"
