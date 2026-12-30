#!/usr/bin/env bash
set -euo pipefail

# Publish the fork's firmware on THIS FORK (the `origin` remote), as a release or as a test build (a pre-release):
#   display-headless-n16r8-firmware.bin        the module's image. Its update downloads this exact name. It carries the
#                                              BlackPill's two slot builds, so it updates both boards.
#   display-headless-n16r8-factory.bin         the module's first install over USB, written at 0x0: its bootloader,
#                                              partition table, OTA data and the image above (merge_module_image.py)
#   display-wide-191-firmware.bin, display-wide-191-factory.bin
#                                              the same two for the wide touch display (LilyGo H681)
#   controller-stm32-blackpill-bootloader.bin  the BlackPill's bootloader, for the ST-Link at 0x08000000 (recovery only)
#   controller-stm32-blackpill-slot-a.bin      slot A, header and image, for the ST-Link at 0x08004000 (recovery only)
#   app-web.zip, app-web.json                  the phone app's web UI and the manifest its live update reads. The APK
#                                              itself is attached later by the fork-apk workflow (releasing.md section 10).
#                                              Not in a test build.
# It builds nothing unless asked (--build), checks that the files really are the clean commit's and carry the version they
# are published as, and then runs `gh release create` against origin. With --dry-run it prints the commands instead and
# publishes nothing. For a release it never creates, moves or pushes a tag. For a test build (--test) it pushes the new
# tag itself; it never moves one.
# Scheme, reasons and the steps: releasing.md. Not for upstream: the target is read from `git remote get-url origin`,
# and a target of jniebuhr/gaggimate is refused. scripts/release.sh is upstream's one-off script and is not used here.

usage() {
    cat <<'EOF'
Usage: fork/scripts/release/release_fork.sh [options] <tag>    a release, marked latest (what the module's own Update offers)
       fork/scripts/release/release_fork.sh [options] --test   a test build of HEAD, published as a pre-release

  <tag>                 v<X>.<Y>.<Z>-mateuino<N>: upstream's release X.Y.Z, the fork's build N,
                        for example v1.10.0-mateuino1 (releasing.md section 3.1)
  --test                Publish HEAD as the pre-release v<X>.<Y>.<Z>-g<sha7>: upstream's release X.Y.Z (the highest v* tag
                        merged into HEAD) and the commit. The script pushes that tag to origin itself and asks nothing. A
                        module installs it only when told to by name: fork/scripts/bench/gm.py update <tag>.

Checks, then stages the assets in out/fork-release/<tag>/ and runs `gh release create` on origin. Run it from the commit to
publish with a clean tree. For a release, push its tag first: the release uses the tag that is already on origin.

Options:
  --dry-run             Run every check, stage the files and print the commands; publish and push nothing. A release's tag
                        push still to do is printed as TODO and does not fail the dry run.
  --ignore-tag-state    Dry run only. Report as warnings: no such tag, HEAD is not the tag, dirty tree, images not stamped
                        with the version. For looking at the rest before a tag exists.
  --build               Build first: the web UI, the controller's slot builds (fork/scripts/build/build_controller_images.sh), then
                        the bootloader, the module and the wide display. Default: use what is in .pio/build.
  --display ENV         With --test: build, check and publish only this display's images (display-headless-n16r8 or
                        display-wide-191), when only that board is to install the test build. The other cannot install it.
  --skip-web            With --build: do not rebuild the web UI; use src/display/webassets/ as it is.
  --no-app-bundle       Do not build and attach the phone app's web bundle (app-web.zip, app-web.json). It needs Node and
                        takes a minute; without it a release does not update the app's UI. A test build never has it.
  --build-dir DIR       Where PlatformIO put its output (default .pio/build), inside this checkout. Not with --build,
                        which builds there.
  --notes-file FILE     Release notes (default: a generated text with commit, files and SHA-256).
  --draft               Create a draft, visible only to the owner until published in the GitHub UI. The module sees no draft.
  --yes                 Publish a release without asking to type the tag (for an agent the owner told to publish it).
  -h, --help            This help.

Without --yes, a release asks you to type the tag before it publishes, and refuses to run without a terminal.
EOF
}

die() {
    echo "release_fork.sh: $*" >&2
    exit 1
}

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"

# The boards that can sit on J1. Each asks a release for <env>-firmware.bin (GM_OTA_DISPLAY_FIRMWARE, fork/platformio.ini).
DISPLAY_ENVS=(display-headless-n16r8 display-wide-191)
has_display() { [[ " ${DISPLAY_ENVS[*]} " == *" $1 "* ]]; }
BOOT_ENV="stm32-bootloader"
BOOT_ASSET="controller-stm32-blackpill-bootloader.bin"
SLOT_A_ASSET="controller-stm32-blackpill-slot-a.bin"
UPSTREAM_REPO="jniebuhr/gaggimate"
# The tags of test builds, as scripts/auto_firmware_version.py excludes them from every other build's version.
TEST_TAG_GLOB="v*-g[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]"
IMAGES_DIR="src/display/controllerimages"
BOOT_SECTOR_BYTES=16384 # sector 0, the bootloader's (firmware-update.md 3)

TAG=""
TEST=0
YES=0
DRY_RUN=0
IGNORE_TAG_STATE=0
BUILD=0
SKIP_WEB=0
NO_APP_BUNDLE=0
DRAFT=0
ONLY_DISPLAY=""
BUILD_DIR=".pio/build"
NOTES_FILE=""

while [[ $# -gt 0 ]]; do
    case "$1" in
    --test) TEST=1; shift ;;
    --yes) YES=1; shift ;;
    --dry-run) DRY_RUN=1; shift ;;
    --ignore-tag-state) IGNORE_TAG_STATE=1; shift ;;
    --build) BUILD=1; shift ;;
    --skip-web) SKIP_WEB=1; shift ;;
    --no-app-bundle) NO_APP_BUNDLE=1; shift ;;
    --draft) DRAFT=1; shift ;;
    --display)
        [[ $# -ge 2 ]] || die "--display needs a value"
        ONLY_DISPLAY="$2"
        shift 2
        ;;
    --build-dir)
        [[ $# -ge 2 ]] || die "--build-dir needs a value"
        BUILD_DIR="$2"
        shift 2
        ;;
    --notes-file)
        [[ $# -ge 2 ]] || die "--notes-file needs a value"
        NOTES_FILE="$2"
        shift 2
        ;;
    -h | --help)
        usage
        exit 0
        ;;
    -*) die "unknown option: $1 (see --help)" ;;
    *)
        [[ -z "$TAG" ]] || die "unexpected argument: $1"
        TAG="$1"
        shift
        ;;
    esac
done

if [[ $BUILD -eq 1 && "$BUILD_DIR" != ".pio/build" ]]; then
    die "--build builds into .pio/build, so --build-dir would check other files than the ones it built; use one or the other"
fi

if [[ $TEST -eq 1 ]]; then
    [[ -z "$TAG" ]] || die "--test takes no tag: it is made from HEAD"
else
    [[ -n "$TAG" ]] || {
        usage >&2
        exit 1
    }
fi
# The app looks for its bundle only in the latest release, which a test build never is.
if [[ $TEST -eq 1 ]]; then NO_APP_BUNDLE=1; fi
if [[ -n "$ONLY_DISPLAY" ]]; then
    [[ $TEST -eq 1 ]] || die "--display is only for --test: a release carries every display board's image"
    has_display "$ONLY_DISPLAY" || die "--display $ONLY_DISPLAY: not one of ${DISPLAY_ENVS[*]}"
    DISPLAY_ENVS=("$ONLY_DISPLAY")
fi
[[ $IGNORE_TAG_STATE -eq 0 || $DRY_RUN -eq 1 ]] || die "--ignore-tag-state is only allowed together with --dry-run"
[[ $SKIP_WEB -eq 0 || $BUILD -eq 1 ]] || die "--skip-web only makes sense with --build"
[[ -z "$NOTES_FILE" || -f "$NOTES_FILE" ]] || die "notes file not found: $NOTES_FILE"
# A path relative to the caller's folder would name another file, or none, after the cd below.
if [[ -n "$NOTES_FILE" ]]; then
    NOTES_FILE="$(cd "$(dirname "$NOTES_FILE")" && pwd)/$(basename "$NOTES_FILE")"
fi

cd "$ROOT"

# merge_module_image.py reads and writes only inside the checkout, so a build folder elsewhere is refused here, before
# any check runs, rather than at the merge.
# The default .pio/build is inside it, and need not exist yet for --build.
if [[ "$BUILD_DIR" != ".pio/build" ]]; then
    case "$(cd "$BUILD_DIR" 2>/dev/null && pwd -P)/" in
    "$(pwd -P)"/*) ;;
    *) die "--build-dir $BUILD_DIR is not a folder inside this checkout ($ROOT)" ;;
    esac
fi

PYTHON="${PYTHON:-python}"
command -v "$PYTHON" >/dev/null 2>&1 || PYTHON=python3
command -v "$PYTHON" >/dev/null 2>&1 || die "python not found: it is needed to check the controller images"
export PYTHONUTF8=1

FAILURES=0
WARNINGS=0
TODOS=()
ok() { echo "  ok    $*"; }
bad() { echo "  FAIL  $*"; FAILURES=$((FAILURES + 1)); }
warn() { echo "  WARN  $*"; WARNINGS=$((WARNINGS + 1)); }
# A check about the tag, the commit or the version stamp: a warning under --ignore-tag-state, a failure otherwise.
tagbad() {
    if [[ $IGNORE_TAG_STATE -eq 1 ]]; then
        warn "$* (ignored: --ignore-tag-state)"
    else
        bad "$*"
    fi
}
# Something the owner does between the dry run and the real run (pushing a tag): a failure only in a real run.
todo() {
    if [[ $DRY_RUN -eq 1 ]]; then
        echo "  TODO  $1"
        TODOS+=("$2")
    else
        bad "$1; do this first: $2"
    fi
}
fsize() { wc -c <"$1" | tr -d '[:space:]'; }
# grep a binary for a fixed string, or for a fixed string followed by a NUL byte (a whole C string).
has_str() { LC_ALL=C grep -a -q -F -- "$2" "$1"; }
has_cstr() { LC_ALL=C grep -a -q -P -- "$(sed 's/[.]/\\./g' <<<"$2")\\x00" "$1"; }
# Is gh there and signed in? Only then can the checks read the fork's releases and Actions.
GH_OK=0
if command -v gh >/dev/null 2>&1 && gh auth status >/dev/null 2>&1; then GH_OK=1; fi

# --- 1. what is published, and where (never upstream) ------------------------------------------------------------------
echo "==> What and where"
if [[ $TEST -eq 1 ]]; then
    # The highest upstream number among the tags merged into HEAD: a release of the fork carries it in its name, too.
    BASE="$(git tag --merged HEAD --list 'v*' | sed -n -E 's/^(v[0-9]+\.[0-9]+\.[0-9]+).*/\1/p' | sort -V | tail -n 1)"
    [[ -n "$BASE" ]] || die "no v* tag is merged into HEAD, so there is no upstream version to name the test build after"
    TAG="$BASE-g$(git rev-parse HEAD | cut -c1-7)"
    ok "test build $TAG: upstream $BASE and the commit, to be published as a pre-release"
else
    # No dot after "mateuino": the module's version parser splits on dots and would read -mateuino.1 and -mateuino.2 as
    # equal.
    [[ "$TAG" =~ ^v[0-9]+\.[0-9]+\.[0-9]+-mateuino[1-9][0-9]*$ ]] ||
        die "'$TAG' does not match the fork's scheme v<X>.<Y>.<Z>-mateuino<N>, for example v1.10.0-mateuino1 (releasing.md section 3.1)"
    ok "release $TAG follows the scheme"
fi

ORIGIN_URL="$(git remote get-url origin)" || die "no 'origin' remote"
# An https URL can carry a token as its user info: never print that part (AGENTS.md hard rule 4).
ORIGIN_SHOWN="$(sed -E 's#^(https?://)[^@/]*@#\1#' <<<"$ORIGIN_URL")"
REPO="$(sed -E 's#^(git@github\.com:|ssh://git@github\.com/|https://([^@/]+@)?github\.com/)##; s#\.git$##; s#/$##' <<<"$ORIGIN_URL")"
[[ "$REPO" =~ ^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$ ]] || die "could not read OWNER/REPO from origin ($ORIGIN_SHOWN)"
REPO_LC="$(tr '[:upper:]' '[:lower:]' <<<"$REPO")"
[[ "$REPO_LC" != "$UPSTREAM_REPO" ]] || die "origin is $UPSTREAM_REPO (upstream); this script publishes on the fork only"
if UPSTREAM_URL="$(git remote get-url upstream 2>/dev/null)"; then
    [[ "$ORIGIN_URL" != "$UPSTREAM_URL" ]] || die "origin and upstream are the same URL; refusing"
fi
ok "target repository $REPO (from origin: $ORIGIN_SHOWN)"

HEAD_SHA="$(git rev-parse HEAD)"
BRANCH="$(git branch --show-current || true)"
ok "HEAD ${HEAD_SHA:0:10} on ${BRANCH:-detached HEAD}"

# --- 2. the commit and the version stamp it builds with ------------------------------------------------------------------
echo "==> Commit and version stamp (the image must be the clean commit, stamped as it is published)"
# Untracked files count too: a source file not yet added would be built in but is not in the tag's tree. Every file the
# build generates is git-ignored, and ignored files are not listed. The option overrides status.showUntrackedFiles.
if [[ -n "$(git status --porcelain --untracked-files=normal)" ]]; then
    tagbad "working tree has uncommitted changes or untracked files (git status)"
else
    ok "working tree clean (no changes, no untracked files)"
fi

# What scripts/auto_firmware_version.py stamps: git describe, or v0.0.0-g<sha> in the fork's envs when no v* tag is reachable.
# A test build's version is pinned instead (GM_BUILD_VERSION), because its tag is not made locally.
DESCRIBE="$(git describe --tags --dirty --match 'v*' --exclude "$TEST_TAG_GLOB" 2>/dev/null || true)"
if [[ $TEST -eq 1 ]]; then
    STAMP="$TAG"
    ok "the build is stamped $TAG (GM_BUILD_VERSION)"
else
    if [[ -n "$DESCRIBE" ]]; then
        STAMP="$DESCRIBE"
    else
        STAMP="v0.0.0-g$(git describe --always --dirty --abbrev=7 --exclude '*')"
    fi
    TAG_SHA="$(git rev-parse -q --verify "refs/tags/${TAG}^{commit}" || true)"
    if [[ -z "$TAG_SHA" ]]; then
        tagbad "tag $TAG does not exist locally; create it on the commit to release: git tag -a $TAG -m \"$TAG\""
    elif [[ "$TAG_SHA" != "$HEAD_SHA" ]]; then
        tagbad "tag $TAG points at ${TAG_SHA:0:10}, HEAD is ${HEAD_SHA:0:10}; check out the tagged commit"
    else
        ok "tag $TAG points at HEAD"
    fi
    if [[ "$DESCRIBE" == "$TAG" ]]; then
        ok "git describe --tags --dirty --match 'v*' prints exactly $TAG"
    else
        tagbad "the build would stamp '$STAMP', not $TAG (git describe --tags --dirty --match 'v*')"
    fi
fi

# --- 3. optional build ----------------------------------------------------------------------------------------------------
if [[ $BUILD -eq 1 ]]; then
    if [[ $FAILURES -ne 0 ]]; then
        die "not building: the checks above failed, so the image would carry the wrong version"
    fi
    # A test-fault build (faults-and-watchdog.md section 9.3) or any other extra flag must never ride along into a published image.
    [[ -z "${PLATFORMIO_BUILD_FLAGS:-}" ]] || die "PLATFORMIO_BUILD_FLAGS is set ($PLATFORMIO_BUILD_FLAGS); unset it first"
    [[ -z "${GM_BUILD_VERSION:-}" ]] || die "GM_BUILD_VERSION is set ($GM_BUILD_VERSION); unset it first"
    if [[ $TEST -eq 1 ]]; then export GM_BUILD_VERSION="$TAG"; fi
    echo "==> Build"
    PIO=()
    if command -v pio >/dev/null 2>&1; then PIO=(pio)
    elif command -v platformio >/dev/null 2>&1; then PIO=(platformio)
    elif "$PYTHON" -m platformio --version >/dev/null 2>&1; then PIO=("$PYTHON" -m platformio)
    fi
    [[ ${#PIO[@]} -gt 0 ]] || die "PlatformIO not found (tried pio, platformio, $PYTHON -m platformio)"
    if [[ $SKIP_WEB -eq 0 ]]; then
        echo "  web UI: scripts/build_webui.sh"
        bash scripts/build_webui.sh
    fi
    echo "  controller slot builds: fork/scripts/build/build_controller_images.sh"
    PYTHON="$PYTHON" bash fork/scripts/build/build_controller_images.sh
    # One run for all: PlatformIO takes its project checksum once per run. A run that adds source files (ca_bundle.c on the
    # first module build of a tree) wipes .pio/build at the next run, which is why the images are copied out below.
    TARGETS=(-e "$BOOT_ENV")
    for env in "${DISPLAY_ENVS[@]}"; do TARGETS+=(-e "$env"); done
    echo "  bootloader and display boards: ${PIO[*]} run ${TARGETS[*]}"
    "${PIO[@]}" run "${TARGETS[@]}"
fi

# --- 4. the display boards' images ------------------------------------------------------------------------------------------
WEB_BLOB="src/display/webassets/web_ui.bin"
IMAGE_A="$IMAGES_DIR/controller-a.bin"
IMAGE_B="$IMAGES_DIR/controller-b.bin"
IMAGES_HEADER="$IMAGES_DIR/controller_images.h"
IMAGES_OK=1 # until an image turns out not to hold both slot builds

check_display_image() {
    local DISPLAY_ENV="$1"
    echo "==> Display image ($DISPLAY_ENV)"
    local DISPLAY_ASSET="$DISPLAY_ENV-firmware.bin"
    local DISPLAY_BIN="$BUILD_DIR/$DISPLAY_ENV/firmware.bin"
    local DISPLAY_MAP="$BUILD_DIR/$DISPLAY_ENV/firmware.map"
    local HOLDS_IMAGES=0 part WEB_SIZE MAP_HEX PAIR IMAGES_VERSION MISSING

    # The first-install image adds the env's ESP32 bootloader and partition table to the app (merge_module_image.py).
    for part in bootloader.bin partitions.bin; do
        if [[ -f "$BUILD_DIR/$DISPLAY_ENV/$part" ]]; then
            ok "$BUILD_DIR/$DISPLAY_ENV/$part, $(fsize "$BUILD_DIR/$DISPLAY_ENV/$part") bytes"
        else
            bad "$BUILD_DIR/$DISPLAY_ENV/$part not found: the first-install image needs it; build $DISPLAY_ENV or pass --build"
        fi
    done

    if [[ ! -f "$DISPLAY_BIN" ]]; then
        bad "$DISPLAY_BIN not found; build it (python -m platformio run -e $DISPLAY_ENV) or pass --build"
    else
        ok "$DISPLAY_BIN, $(fsize "$DISPLAY_BIN") bytes"
        # ESP-IDF app images start with the magic byte 0xE9.
        if [[ "$(od -An -tx1 -N1 "$DISPLAY_BIN" | tr -d '[:space:]')" == "e9" ]]; then
            ok "starts with the ESP app image magic byte 0xe9"
        else
            bad "$DISPLAY_BIN is not an ESP32 app image (first byte is not 0xe9)"
        fi

        # The web UI must be the real bundle, not the 1-byte stub a bare build links in (L-136).
        if [[ ! -f "$WEB_BLOB" ]]; then
            bad "$WEB_BLOB not found; run scripts/build_webui.sh, then rebuild"
        else
            WEB_SIZE="$(fsize "$WEB_BLOB")"
            if [[ "$WEB_SIZE" -le 1 ]]; then
                bad "$WEB_BLOB is $WEB_SIZE byte: that is the empty stub, the board would serve no web UI. Run scripts/build_webui.sh and rebuild"
            else
                ok "$WEB_BLOB is the real bundle ($WEB_SIZE bytes, not the 1-byte stub)"
                if [[ "$WEB_BLOB" -nt "$DISPLAY_BIN" ]]; then
                    bad "$WEB_BLOB is newer than $DISPLAY_BIN: the image was linked before the current web UI was built; rebuild"
                else
                    ok "image is newer than the web UI bundle"
                fi
                # The link map says how many bytes of web_ui.bin went into the image. web_ui_blob.S ends with `.align 4`,
                # so the contribution is the bundle's size rounded up to a multiple of 4 (T-88).
                if [[ -f "$DISPLAY_MAP" ]]; then
                    MAP_HEX="$(LC_ALL=C grep -a -E '^ +0x[0-9a-f]+ +0x[0-9a-f]+ .*web_ui_blob\.S\.o[[:space:]]*$' "$DISPLAY_MAP" | awk 'NR==1 {print $2}' || true)"
                    if [[ -z "$MAP_HEX" ]]; then
                        bad "no web_ui_blob.S.o contribution in $DISPLAY_MAP: the web UI is not in the image"
                    elif [[ "$((MAP_HEX))" -ne "$(((WEB_SIZE + 3) / 4 * 4))" ]]; then
                        bad "the image holds $((MAP_HEX)) bytes of web UI, $WEB_BLOB has $WEB_SIZE (padded to $(((WEB_SIZE + 3) / 4 * 4))); rebuild"
                    else
                        ok "link map: the image embeds all $WEB_SIZE bytes of the web UI bundle (padded to $((MAP_HEX)))"
                    fi
                else
                    bad "$DISPLAY_MAP not found: cannot confirm which web UI is in the image"
                fi
            fi
        fi

        # What the module will do after it is flashed with this image.
        if has_str "$DISPLAY_BIN" "github.com/$REPO/releases/"; then
            ok "image holds the release URL https://github.com/$REPO/releases/"
        else
            bad "image does not hold https://github.com/$REPO/releases/ (fork/platformio.ini GM_OTA_RELEASE_URL does not match origin?)"
        fi
        if has_str "$DISPLAY_BIN" "$UPSTREAM_REPO/releases"; then
            bad "image holds upstream's release URL ($UPSTREAM_REPO/releases): it would update from upstream"
        else
            ok "image holds no upstream release URL"
        fi
        if has_cstr "$DISPLAY_BIN" "$DISPLAY_ASSET"; then
            ok "image asks for the asset name $DISPLAY_ASSET"
        else
            bad "image does not hold the asset name $DISPLAY_ASSET (fork/platformio.ini GM_OTA_DISPLAY_FIRMWARE)"
        fi
        if has_cstr "$DISPLAY_BIN" "$STAMP"; then
            ok "image is stamped with the version $STAMP"
        else
            tagbad "image is not stamped with $STAMP (built before the tag, from another commit, dirty, or without tags in the checkout)"
        fi

        # Since SQ-02 the module carries the controller: a module built without the slot builds only warns, and then never
        # updates the BlackPill (T-32, firmware-update.md 11.4).
        echo "==> Controller slot builds inside the $DISPLAY_ENV image"
        if [[ ! -f "$IMAGES_HEADER" ]] || ! grep -q '^#define GM_CONTROLLER_IMAGE_COUNT 2$' "$IMAGES_HEADER"; then
            bad "$DISPLAY_ENV was built without the controller's slot builds ($IMAGES_HEADER has none): it would never update the BlackPill. Run fork/scripts/build/build_controller_images.sh, then build $DISPLAY_ENV again (or pass --build)"
        elif ! PAIR="$("$PYTHON" fork/scripts/build/embed_controller_images.py --dir "$IMAGES_DIR" --check 2>&1)"; then
            bad "$PAIR"
        else
            ok "${PAIR#embed_controller_images: }"
            IMAGES_VERSION="$(sed -n 's/^static const char \*const CONTROLLER_IMAGES_VERSION = "\(.*\)";$/\1/p' "$IMAGES_HEADER")"
            if [[ "$IMAGES_VERSION" == "$STAMP" ]]; then
                ok "both slot builds are stamped $STAMP"
            else
                tagbad "the slot builds are stamped '$IMAGES_VERSION', not $STAMP"
            fi
            if [[ "$IMAGE_A" -nt "$DISPLAY_BIN" || "$IMAGE_B" -nt "$DISPLAY_BIN" ]]; then
                bad "$IMAGES_DIR holds slot builds newer than $DISPLAY_BIN: it was linked before them; build it again"
            fi
            # The decisive check: both images, byte for byte, inside the file the module downloads.
            if MISSING="$("$PYTHON" - "$DISPLAY_BIN" "$IMAGE_A" "$IMAGE_B" <<'EOF'
import sys
image = open(sys.argv[1], "rb").read()
print(" ".join(path for path in sys.argv[2:] if image.find(open(path, "rb").read()) < 0))
EOF
            )" && [[ -z "$MISSING" ]]; then
                ok "the $DISPLAY_ENV image holds both slot builds byte for byte"
                HOLDS_IMAGES=1
            else
                bad "the $DISPLAY_ENV image does not hold ${MISSING:-the slot builds}: it was built with other images; build it again"
            fi
        fi
    fi
    [[ $HOLDS_IMAGES -eq 1 ]] || IMAGES_OK=0
}
for env in "${DISPLAY_ENVS[@]}"; do check_display_image "$env"; done

# --- 5. the ST-Link images (recovery; never sent over the air) ------------------------------------------------------------
echo "==> Bootloader image ($BOOT_ENV), for the ST-Link"
BOOT_BIN="$BUILD_DIR/$BOOT_ENV/firmware.bin"
if [[ ! -f "$BOOT_BIN" ]]; then
    bad "$BOOT_BIN not found; build it (python -m platformio run -e $BOOT_ENV) or pass --build"
else
    BSIZE="$(fsize "$BOOT_BIN")"
    if [[ "$BSIZE" -lt 1024 || "$BSIZE" -gt "$BOOT_SECTOR_BYTES" ]]; then
        bad "$BOOT_BIN is $BSIZE bytes; the bootloader fills at most sector 0 ($BOOT_SECTOR_BYTES bytes)"
    else
        ok "$BOOT_BIN, $BSIZE bytes, fits sector 0"
    fi
    # Cortex-M vector table: word 0 = initial stack pointer in RAM, word 1 = reset vector in sector 0 with the Thumb bit set.
    read -r B0 B1 B2 B3 B4 B5 B6 B7 < <(od -An -tx1 -N8 "$BOOT_BIN")
    SP=$((16#$B3$B2$B1$B0))
    RESET=$((16#$B7$B6$B5$B4))
    # The reset handler must also lie inside the bytes this file supplies: past them, sector 0 holds erased flash.
    if [[ $SP -ge $((16#20000000)) && $SP -le $((16#20020000)) && $RESET -ge $((16#08000000)) && $RESET -lt $((16#08004000)) &&
        $((RESET & 1)) -eq 1 && $((RESET & ~1)) -lt $((16#08000000 + BSIZE)) ]]; then
        printf '  ok    vector table: stack pointer 0x%08x, reset vector 0x%08x in sector 0, inside the file\n' "$SP" "$RESET"
    else
        printf '  FAIL  not the STM32F411 bootloader: stack pointer 0x%08x, reset vector 0x%08x\n' "$SP" "$RESET"
        FAILURES=$((FAILURES + 1))
    fi
    # It carries no version stamp, so only a build in this run is known to be this commit's.
    if [[ $BUILD -eq 0 ]]; then
        warn "the bootloader carries no version stamp: nothing shows it is this commit's build; --build makes sure"
    fi
fi
echo "==> Slot A image, for the ST-Link"
if [[ $IMAGES_OK -eq 1 ]]; then
    ok "made at staging from $IMAGE_A, the slot A build the display images hold: header (sequence 1, confirmed) and image"
else
    bad "needs the slot A build that the display images hold (see above)"
fi

# --- 6. upstream's workflows must not publish under the fork's release names -------------------------------------------
# upstream's build.yml runs on every pushed v* tag and build-nightly.yml on every push to master; both publish upstream's
# images as releases (build-nightly.yml moves the nightly tag). On the fork they have to stay disabled (T-38). The fork's
# own workflows (fork-*.yml) are not upstream's: fork-apk.yml attaches the APK to a release the owner published.
echo "==> Upstream's publishing workflows on the fork"
PUBLISHERS=()
for wf in .github/workflows/*.yml .github/workflows/*.yaml; do
    [[ -f "$wf" ]] || continue
    [[ "$(basename "$wf")" != fork-* ]] || continue
    if grep -q -E 'uses: *[^ ]*(release-action|nightly-release|action-gh-release)|gh release (create|upload|edit|delete)' "$wf"; then
        PUBLISHERS+=("$(basename "$wf")")
    fi
done
if [[ ${#PUBLISHERS[@]} -eq 0 ]]; then
    ok "no workflow in .github/workflows publishes releases"
elif [[ $GH_OK -eq 0 ]]; then
    if [[ $DRY_RUN -eq 1 ]]; then
        warn "gh is not installed or not signed in: cannot check that ${PUBLISHERS[*]} are disabled on $REPO"
    else
        bad "gh is not installed or not signed in (gh auth login)"
    fi
elif [[ "$(gh api "repos/$REPO/actions/permissions" --jq .enabled 2>/dev/null || echo unknown)" == "false" ]]; then
    ok "Actions are off on $REPO: no workflow runs"
else
    for wf in "${PUBLISHERS[@]}"; do
        STATE="$(gh api "repos/$REPO/actions/workflows/$wf" --jq .state 2>/dev/null || echo unknown)"
        case "$STATE" in
        disabled_*) ok "$wf is disabled on $REPO ($STATE)" ;;
        active) bad "$wf is active on $REPO: it would publish upstream's images under the fork's release names. Disable it: gh workflow disable $wf --repo $REPO" ;;
        *) bad "$wf publishes releases, and its state on $REPO is '$STATE' (not pushed yet?). Once pushed it runs; disable it right away: gh workflow disable $wf --repo $REPO" ;;
        esac
    done
fi

# --- 7. the tag and the release on origin -----------------------------------------------------------------------------------
echo "==> On origin"
remote_sha() {
    local refs sha
    refs="$(git ls-remote --tags origin "refs/tags/$1" "refs/tags/$1^{}" 2>/dev/null)" || return 1
    sha="$(awk '/\^\{\}$/ {print $1}' <<<"$refs")"
    [[ -n "$sha" ]] || sha="$(awk 'NR==1 {print $1}' <<<"$refs")"
    echo "$sha"
}
PUSH_TAG=0
if ! REMOTE_SHA="$(remote_sha "$TAG")"; then
    tagbad "could not read the tags on origin (offline or no access)"
elif [[ -z "$REMOTE_SHA" ]]; then
    if [[ $TEST -eq 1 ]]; then
        PUSH_TAG=1
        ok "tag $TAG is not on origin yet: a real run pushes it"
    else
        todo "tag $TAG is not on origin yet" "git push origin $TAG"
    fi
elif [[ "$REMOTE_SHA" != "$HEAD_SHA" ]]; then
    tagbad "tag $TAG on origin points at ${REMOTE_SHA:0:10}, not HEAD ${HEAD_SHA:0:10}"
else
    ok "tag $TAG is on origin at HEAD"
fi

EXISTING=""
if [[ $GH_OK -eq 1 ]]; then
    EXISTING="$(gh release view "$TAG" --repo "$REPO" --json name --jq .name 2>/dev/null || true)"
    if [[ -z "$EXISTING" ]]; then
        ok "$REPO has no release $TAG yet"
    elif [[ $TEST -eq 1 && "$REMOTE_SHA" == "$HEAD_SHA" ]]; then
        # Nothing to do only if every board can install it: published, not a draft, and with each board's image.
        WANTED="$(printf '"%s-firmware.bin",' "${DISPLAY_ENVS[@]}")"
        STATE="$(gh release view "$TAG" --repo "$REPO" --json isDraft,assets \
            --jq "\"\(.isDraft) \([${WANTED%,}] - [.assets[].name] == [])\"" 2>/dev/null || true)"
        if [[ "$STATE" == "false true" ]]; then
            echo
            echo "==> $TAG is already published: https://github.com/$REPO/releases/tag/$TAG"
            exit 0
        fi
        bad "$REPO has a release $TAG that a board cannot install (a draft, or a display image is missing): delete it in GitHub and run again"
    else
        bad "$REPO already has a release $TAG ('$EXISTING'); not overwriting it (delete it in GitHub first if that is what you want)"
    fi
elif [[ $DRY_RUN -eq 1 ]]; then
    warn "gh is not installed or not signed in: cannot read the releases on $REPO"
else
    bad "gh is not installed or not signed in (gh auth login)"
fi

if [[ $FAILURES -ne 0 ]]; then
    echo
    echo "release_fork.sh: $FAILURES check(s) failed; nothing staged, nothing published." >&2
    exit 1
fi

# --- 8. stage the assets and the notes ------------------------------------------------------------------------------------
STAGE="out/fork-release/$TAG"
echo "==> Staging in $STAGE"
rm -rf "$STAGE"
mkdir -p "$STAGE"
ASSETS=()
for env in "${DISPLAY_ENVS[@]}"; do
    cp "$BUILD_DIR/$env/firmware.bin" "$STAGE/$env-firmware.bin"
    if ! "$PYTHON" fork/scripts/build/merge_module_image.py "$BUILD_DIR/$env" --app "$STAGE/$env-firmware.bin" \
        -o "$STAGE/$env-factory.bin" | sed 's/^/  /'; then
        die "could not merge the first-install image of $env; nothing was published"
    fi
    ASSETS+=("$env-firmware.bin" "$env-factory.bin")
done
cp "$BOOT_BIN" "$STAGE/$BOOT_ASSET"
"$PYTHON" fork/scripts/build/gm_slot_header.py "$IMAGE_A" --slot 0 -o "$STAGE/$SLOT_A_ASSET" | sed 's/^/  /'
ASSETS+=("$BOOT_ASSET" "$SLOT_A_ASSET")
if [[ $NO_APP_BUNDLE -eq 0 ]]; then
    # The phone app's web UI, built for this fork's releases (APP_RELEASE_REPO) and named as the tag, so that the app's
    # update (web/src/app/updates.js) finds it under releases/latest and the APK built from the tag carries the same version.
    echo "==> The phone app's web bundle"
    command -v node >/dev/null 2>&1 || die "node not found: it builds the app's web bundle (or pass --no-app-bundle)"
    [[ -d web/node_modules ]] || (cd web && npm ci --ignore-scripts) | sed 's/^/  /'
    APP_RELEASE_REPO="$REPO" GITHUB_REPOSITORY="$REPO" BUNDLE_VERSION="$TAG" \
        bash web/scripts/package-app-bundle.sh "$STAGE" "$TAG" | sed 's/^/  /'
    [[ -f "$STAGE/app-web.zip" && -f "$STAGE/app-web.json" ]] || die "the app's web bundle was not made"
    ASSETS+=(app-web.zip app-web.json)
fi
SUMS="$(cd "$STAGE" && sha256sum "${ASSETS[@]}")"
echo "$SUMS" | sed 's/^/  /'

if [[ -n "$NOTES_FILE" ]]; then
    NOTES="$NOTES_FILE"
else
    NOTES="$STAGE/RELEASE_NOTES.md"
    {
        if [[ $TEST -eq 1 ]]; then
            echo "Test build $TAG of the fork, built from commit \`${HEAD_SHA:0:10}\`. Not a release: a module installs it only when told to by name."
        else
            echo "MateUino $TAG: GaggiMate firmware for Gaggiuino hardware, built from commit \`${HEAD_SHA:0:10}\`."
        fi
        echo
        echo "| File | Use |"
        echo "|---|---|"
        if has_display display-headless-n16r8; then
            echo "| \`display-headless-n16r8-firmware.bin\` | The ESP32-S3 N16R8 headless module. Its own update (web UI or app) downloads this file from this fork. It carries the BlackPill's controller ($STAMP) and installs it over J1 at the module's next start. |"
            echo "| \`display-headless-n16r8-factory.bin\` | The module's first install over USB (from Gaggiuino or a blank module): write it at 0x0, with the install guide's browser flasher or esptool. It holds the ESP32 bootloader, the partition table and the image above. |"
        fi
        if has_display display-wide-191; then
            echo "| \`display-wide-191-firmware.bin\`, \`display-wide-191-factory.bin\` | The wide touch display (LilyGo T-Display-S3 AMOLED 1.91\" touch) on J1: its update over Wi-Fi, with the BlackPill's controller ($STAMP), and its first install over USB, written at 0x0. |"
        fi
        echo "| \`$BOOT_ASSET\` | The BlackPill's bootloader, for the ST-Link only: write it at 0x08000000. Recovery; never sent over the air. |"
        echo "| \`$SLOT_A_ASSET\` | The BlackPill's controller in slot A (header and image), for the ST-Link only: write it at 0x08004000 and erase sector 6 (0x08040000), as \`pio run -e controller-stm32-blackpill-a -t upload\` does. Recovery; never sent over the air. |"
        if [[ $NO_APP_BUNDLE -eq 0 ]]; then
            echo "| \`app-web.zip\`, \`app-web.json\` | The phone app's web UI and the manifest the fork's APK reads to update it (no new APK needed). |"
        fi
        echo "| \`mateuino.apk\` | The fork's phone app, signed with the fork's key, attached by the fork-apk workflow a few minutes after a release is published (none on a test build). Installs beside the store app. |"
        echo
        echo "Experimental. The controller switches a mains heater: read fork/docs/safety/mains-test-rules.md, fork/docs/runbooks/rollback.md and fork/docs/runbooks/releasing.md in the repository before flashing."
        echo "Licence: CC BY-NC-SA 4.0, as GaggiMate."
        echo
        echo "SHA-256:"
        echo
        echo '```'
        echo "$SUMS"
        echo '```'
    } >"$NOTES"
fi

# --- 9. the publish commands ------------------------------------------------------------------------------------------------
FILES=()
for asset in "${ASSETS[@]}"; do FILES+=("$STAGE/$asset"); done
CMD=(gh release create "$TAG" --repo "$REPO" --verify-tag --title "$TAG" --notes-file "$NOTES")
if [[ $TEST -eq 1 ]]; then
    CMD+=(--prerelease --latest=false)
    [[ $DRAFT -eq 0 ]] || CMD+=(--draft)
elif [[ $DRAFT -eq 1 ]]; then
    CMD+=(--draft)
else
    CMD+=(--latest)
fi
PUSH=(git push origin "$HEAD_SHA:refs/tags/$TAG")
CMD+=("${FILES[@]}")

print_cmd() {
    printf '  '
    printf '%q ' "$@"
    echo
}

echo
if [[ $DRY_RUN -eq 1 ]]; then
    echo "==> DRY RUN: nothing is published. Warnings: $WARNINGS."
    if [[ ${#TODOS[@]} -gt 0 ]]; then
        echo "Before the real run, push the tag (this script does not push a release's tag):"
        for t in "${TODOS[@]}"; do echo "  $t"; done
    fi
    echo "The commands a real run would execute:"
    if [[ $PUSH_TAG -eq 1 ]]; then print_cmd "${PUSH[@]}"; fi
    print_cmd "${CMD[@]}"
    exit 0
fi

if [[ $TEST -eq 0 && $YES -eq 0 ]]; then
    [[ -t 0 ]] || die "a release needs a terminal to ask for confirmation, or --yes"
    echo "About to create release $TAG on https://github.com/$REPO ($([[ $DRAFT -eq 1 ]] && echo draft || echo 'public, marked latest'))."
    print_cmd "${CMD[@]}"
    read -r -p "Type '$TAG' to publish, anything else cancels: " ANSWER
    [[ "$ANSWER" == "$TAG" ]] || die "cancelled"
fi
if [[ $PUSH_TAG -eq 1 ]]; then
    "${PUSH[@]}"
fi
# The tag may have moved meanwhile (while the prompt was open, say): read it again right before publishing.
NOW_SHA="$(remote_sha "$TAG")" || die "could not read the tags on origin again; nothing was published"
[[ "$NOW_SHA" == "$HEAD_SHA" ]] ||
    die "tag $TAG on origin now points at ${NOW_SHA:0:10}, not HEAD ${HEAD_SHA:0:10}; nothing was published"
"${CMD[@]}"
echo "==> Done: https://github.com/$REPO/releases/tag/$TAG"
if [[ $TEST -eq 1 ]]; then
    if [[ -n "$ONLY_DISPLAY" ]]; then echo "Only $ONLY_DISPLAY can install it."; fi
    echo "Install it on the display board: python fork/scripts/bench/gm.py update $TAG"
fi
