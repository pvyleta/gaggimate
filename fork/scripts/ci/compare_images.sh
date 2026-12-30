#!/usr/bin/env bash
# Builds two commits with the same version stamp and build time, and compares their firmware images.
#
#   fork/scripts/ci/compare_images.sh <base-ref> [env...]
#
# The head is the commit checked out here; uncommitted changes are not built. Without envs it compares the stock
# controller, the STM32 controller, its two slot builds and the bootloader. Both sides are built one after the other in
# the same temporary folder, with the same installed libraries, because the paths of a build end up in its image.
#
# Exit status: 0 every image is identical, 1 at least one differs, 2 the comparison could not be made.
# fork/scripts/ci/image_diff.py says what "identical" allows for.
#
#   GM_COMPARE_DIR   work folder (default $TMPDIR/gm-compare). The images and build logs stay in its out/ folder.
#   GM_COMPARE_HEAD  commit to build as the head instead of HEAD
set -Eeuo pipefail

die() {
    echo "compare_images: $*" >&2
    exit 2
}
# Status 1 means "the images differ", and the CI's stock job accepts it under the stock-binary-changed label. Any other
# failure must not end with set -e's status 1, so it goes through die: status 2, "no comparison".
trap 'die "a command failed at line $LINENO; no comparison was made"' ERR

[[ $# -ge 1 ]] || die "usage: fork/scripts/ci/compare_images.sh <base-ref> [env...]"
base_ref=$1
shift
envs=("$@")
if [[ ${#envs[@]} -eq 0 ]]; then
    envs=(controller controller-stm32-blackpill controller-stm32-blackpill-a controller-stm32-blackpill-b stm32-bootloader)
fi

ROOT="$(git -C "$(dirname "${BASH_SOURCE[0]}")" rev-parse --show-toplevel)"
base=$(git -C "$ROOT" rev-parse --verify --quiet "${base_ref}^{commit}") || die "unknown base ref: $base_ref"
head=$(git -C "$ROOT" rev-parse --verify --quiet "${GM_COMPARE_HEAD:-HEAD}^{commit}") || die "unknown head ref"
if [[ -z "${GM_COMPARE_HEAD:-}" && -n "$(git -C "$ROOT" status --porcelain --untracked-files=no)" ]]; then
    echo "compare_images: warning: uncommitted changes are not built" >&2
fi

export PYTHONUTF8=1
PYTHON="${PYTHON:-python}"
command -v "$PYTHON" >/dev/null 2>&1 || PYTHON=python3

# The stamp keeps the vX.Y.Z shape that the module parses (scripts/auto_firmware_version.py).
export GM_BUILD_VERSION=v0.0.0-gcompare
SOURCE_DATE_EPOCH=$(git -C "$ROOT" show -s --format=%ct "$base")
export SOURCE_DATE_EPOCH

WORK="${GM_COMPARE_DIR:-${TMPDIR:-/tmp}/gm-compare}"
TREE="$WORK/tree"
OUT="$WORK/out"
mkdir -p "$WORK"
# tree/ and out/ are removed below, so never do that in a folder this script did not set up.
if [[ ! -f "$WORK/.gm-compare" && (-e "$TREE" || -e "$OUT") ]]; then
    die "$WORK has a tree/ or out/ that this script did not create"
fi
touch "$WORK/.gm-compare"
mkdir "$WORK/lock" 2>/dev/null || die "another comparison is using $WORK (if none is running, remove $WORK/lock)"

cleanup() {
    trap - ERR # the result is decided by now; a failed clean-up must not turn it into status 2
    git -C "$ROOT" worktree remove --force "$TREE" >/dev/null 2>&1 || rm -rf "$TREE"
    git -C "$ROOT" worktree prune || true
    rmdir "$WORK/lock" || true
}
trap cleanup EXIT

rm -rf "$TREE" "$OUT"
git -C "$ROOT" worktree prune
git -C "$ROOT" worktree add --quiet --detach "$TREE" "$base" || die "cannot create a work tree in $TREE"

has_env() {
    # The fork's envs are in fork/platformio.ini, which platformio.ini reads (extra_configs); an older commit has them in
    # platformio.ini itself. -s: a file that is not there is no error.
    grep -qs "^\[env:$1\]" "$TREE/platformio.ini" "$TREE/fork/platformio.ini"
}

build_side() {
    local side=$1 commit=$2 env file log
    local sensorlib=https://github.com/lewisxhe/SensorLib.git#e3579bc8ec2a2f329c08d1bb3e28ef3ba5b1a205
    git -C "$TREE" checkout --quiet --force --detach "$commit"
    git -C "$TREE" clean -qffdx -e .pio
    rm -rf "$TREE/.pio/build"
    # A commit from before the stamp could be pinned would differ in every image, so it gets the head's version script.
    if ! grep -q GM_BUILD_VERSION "$TREE/scripts/auto_firmware_version.py"; then
        git -C "$ROOT" show "$head:scripts/auto_firmware_version.py" >"$TREE/scripts/auto_firmware_version.py"
        echo "compare_images: the $side cannot pin its stamp; building it with the head's auto_firmware_version.py"
    fi
    # PlatformIO's registry no longer has SensorLib 0.2.3, which older commits ask for: they get the same version from Git.
    for file in platformio.ini lib/GaggiMateController/library.json; do
        if grep -qsE 'lewisxhe/SensorLib( @ |": ")0\.2\.3' "$TREE/$file"; then
            sed -i -e "s|lewisxhe/SensorLib @ 0\.2\.3|$sensorlib|" \
                -e "s|\"lewisxhe/SensorLib\": \"0\.2\.3\"|\"SensorLib\": \"$sensorlib\"|" "$TREE/$file"
            echo "compare_images: SensorLib 0.2.3 from Git in the $side's $file"
        fi
    done
    for env in "${envs[@]}"; do
        mkdir -p "$OUT/$side/$env"
        if ! has_env "$env"; then
            echo "compare_images: the $side has no env $env"
            continue
        fi
        log="$OUT/$side/$env.log"
        echo "compare_images: building $env ($side ${commit:0:7})"
        if ! (cd "$TREE" && "$PYTHON" -m platformio run -e "$env") >"$log" 2>&1; then
            tail -n 60 "$log" >&2
            die "$env did not build on the $side side (log: $log)"
        fi
        # Copy now: the next env's build may wipe .pio/build.
        cp "$TREE/.pio/build/$env/"*.bin "$TREE/.pio/build/$env/"*.elf "$OUT/$side/$env/" ||
            die "could not copy the $side's $env images to $OUT/$side/$env"
    done
}

git -C "$TREE" checkout --quiet --detach "$head"
for env in "${envs[@]}"; do
    has_env "$env" || die "there is no env $env in the head's platformio.ini files"
done

build_side base "$base"
build_side head "$head"

echo "compare_images: base ${base:0:7}, head ${head:0:7}"
status=0
"$PYTHON" "$ROOT/fork/scripts/ci/image_diff.py" "$OUT/base" "$OUT/head" || status=$?
exit "$status"
