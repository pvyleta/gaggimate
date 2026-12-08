#!/usr/bin/env bash
set -euo pipefail

# Publish the fork's firmware on THIS FORK (the `origin` remote), as a release or as the rolling `nightly` pre-release:
#   display-headless-n16r8-firmware.bin        the module's image. Its update (web UI or app) downloads this exact name. Since
#                                              SQ-02 it carries the BlackPill's two slot builds, so it updates both boards.
#   controller-stm32-blackpill-bootloader.bin  the BlackPill's bootloader, for the ST-Link at 0x08000000 (recovery only)
#   controller-stm32-blackpill-slot-a.bin      slot A, header and image, for the ST-Link at 0x08004000 (recovery only)
#   version.txt                                nightly only: the build's version stamp, which a module on the nightly
#                                              channel reads before it downloads anything
# It builds nothing unless asked (--build), checks that the files really are the clean commit's and carry the version they
# are published as, and then runs `gh release create` against origin. With --dry-run it prints the commands instead and
# publishes nothing. It never creates, moves or pushes a tag: it prints the push for the owner.
# Scheme, reasons and the owner's steps: RELEASES.md. Not for upstream: the target is read from `git remote get-url origin`,
# and a target of jniebuhr/gaggimate is refused. scripts/release.sh is upstream's one-off script and is not used here.

usage() {
    cat <<'EOF'
Usage: scripts/release_fork.sh [options] <tag>       a release, marked latest (the module's default update channel)
       scripts/release_fork.sh [options] --nightly   the rolling nightly pre-release (the module's nightly channel)

  <tag>                 v<X>.<Y>.<Z>-gaggifree<N>: upstream's release X.Y.Z, the owner's build N,
                        for example v1.10.0-gaggifree1 (RELEASES.md section 2)
  --nightly             Publish HEAD as the pre-release tagged `nightly`, replacing the one there, with a version.txt that
                        holds the build's stamp, for example v1.10.0-gaggifree1-3-g1a2b3c4. HEAD must be a build after one
                        of the fork's release tags: an untagged stamp (v0.0.0-g<sha>) does not order by age.

Checks, then stages the assets in out/fork-release/<tag or nightly>/ and runs `gh release create` on origin. Run it from the
commit to publish with a clean tree, after pushing the tag (a release) or moving `nightly` to HEAD on origin (a nightly):
the release uses the tag that is already on origin, so no tag is created or moved by this script. Nothing is pushed.

Options:
  --dry-run             Run every check, stage the files and print the commands; publish nothing. The tag push still to
                        do is printed as TODO and does not fail the dry run.
  --ignore-tag-state    Dry run only. Report as warnings: no such tag, HEAD is not the tag, dirty tree, no fork tag before
                        a nightly, images not stamped with the version. For looking at the rest before a tag exists.
  --build               Build first: the web UI, the controller's slot builds (scripts/build_controller_images.sh), then
                        the bootloader and the module. Default: use what is in .pio/build.
  --skip-web            With --build: do not rebuild the web UI; use src/display/webassets/ as it is.
  --build-dir DIR       Where PlatformIO put its output (default .pio/build). Not with --build, which builds there.
  --notes-file FILE     Release notes (default: a generated text with commit, files and SHA-256).
  --draft               Create a draft, visible only to the owner until published in the GitHub UI. The module sees no
                        draft: neither as latest nor as nightly.
  -h, --help            This help.

A real run asks you to type the tag (or "nightly") before it publishes, and refuses to run without a terminal.
EOF
}

die() {
    echo "release_fork.sh: $*" >&2
    exit 1
}

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

DISPLAY_ENV="display-headless-n16r8"
BOOT_ENV="stm32-bootloader"
DISPLAY_ASSET="display-headless-n16r8-firmware.bin"
BOOT_ASSET="controller-stm32-blackpill-bootloader.bin"
SLOT_A_ASSET="controller-stm32-blackpill-slot-a.bin"
VERSION_ASSET="version.txt"
UPSTREAM_REPO="jniebuhr/gaggimate"
NIGHTLY_TAG="nightly"
IMAGES_DIR="src/display/controllerimages"
BOOT_SECTOR_BYTES=16384 # sector 0, the bootloader's (STM32-PORT.md 13.3)

TAG=""
NIGHTLY=0
DRY_RUN=0
IGNORE_TAG_STATE=0
BUILD=0
SKIP_WEB=0
DRAFT=0
BUILD_DIR=".pio/build"
NOTES_FILE=""

while [[ $# -gt 0 ]]; do
    case "$1" in
    --nightly) NIGHTLY=1; shift ;;
    --dry-run) DRY_RUN=1; shift ;;
    --ignore-tag-state) IGNORE_TAG_STATE=1; shift ;;
    --build) BUILD=1; shift ;;
    --skip-web) SKIP_WEB=1; shift ;;
    --draft) DRAFT=1; shift ;;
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

if [[ $NIGHTLY -eq 1 ]]; then
    [[ -z "$TAG" ]] || die "--nightly takes no tag: its version is what git describe says about HEAD"
    RELEASE_TAG="$NIGHTLY_TAG"
else
    [[ -n "$TAG" ]] || {
        usage >&2
        exit 1
    }
    RELEASE_TAG="$TAG"
fi
[[ $IGNORE_TAG_STATE -eq 0 || $DRY_RUN -eq 1 ]] || die "--ignore-tag-state is only allowed together with --dry-run"
[[ $SKIP_WEB -eq 0 || $BUILD -eq 1 ]] || die "--skip-web only makes sense with --build"
[[ -z "$NOTES_FILE" || -f "$NOTES_FILE" ]] || die "notes file not found: $NOTES_FILE"

cd "$ROOT"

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
if [[ $NIGHTLY -eq 1 ]]; then
    ok "nightly: the pre-release tagged $NIGHTLY_TAG, which only a module on the nightly update channel reads"
else
    # No dot after "gaggifree": the module's version parser splits on dots and would read -gaggifree.1 and -gaggifree.2 as
    # equal.
    [[ "$TAG" =~ ^v[0-9]+\.[0-9]+\.[0-9]+-gaggifree[1-9][0-9]*$ ]] ||
        die "'$TAG' does not match the fork's scheme v<X>.<Y>.<Z>-gaggifree<N>, for example v1.10.0-gaggifree1 (RELEASES.md section 2)"
    ok "release $TAG follows the scheme"
fi

ORIGIN_URL="$(git remote get-url origin)" || die "no 'origin' remote"
REPO="$(sed -E 's#^(git@github\.com:|ssh://git@github\.com/|https://([^@/]+@)?github\.com/)##; s#\.git$##; s#/$##' <<<"$ORIGIN_URL")"
[[ "$REPO" =~ ^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$ ]] || die "could not read OWNER/REPO from origin ($ORIGIN_URL)"
REPO_LC="$(tr '[:upper:]' '[:lower:]' <<<"$REPO")"
[[ "$REPO_LC" != "$UPSTREAM_REPO" ]] || die "origin is $UPSTREAM_REPO (upstream); this script publishes on the fork only"
if UPSTREAM_URL="$(git remote get-url upstream 2>/dev/null)"; then
    [[ "$ORIGIN_URL" != "$UPSTREAM_URL" ]] || die "origin and upstream are the same URL; refusing"
fi
ok "target repository $REPO (from origin: $ORIGIN_URL)"

HEAD_SHA="$(git rev-parse HEAD)"
BRANCH="$(git branch --show-current || true)"
ok "HEAD ${HEAD_SHA:0:10} on ${BRANCH:-detached HEAD}"

# --- 2. the commit and the version stamp it builds with ------------------------------------------------------------------
echo "==> Commit and version stamp (the image must be the clean commit, stamped as it is published)"
if [[ -n "$(git status --porcelain --untracked-files=no)" ]]; then
    tagbad "working tree has uncommitted changes to tracked files"
else
    ok "working tree clean (tracked files)"
fi

# What scripts/auto_firmware_version.py stamps: git describe, or v0.0.0-g<sha> in the fork's envs when no v* tag is reachable.
DESCRIBE="$(git describe --tags --dirty --match 'v*' 2>/dev/null || true)"
if [[ -n "$DESCRIBE" ]]; then
    STAMP="$DESCRIBE"
else
    STAMP="v0.0.0-g$(git describe --always --dirty --abbrev=7 --exclude '*')"
fi

if [[ $NIGHTLY -eq 0 ]]; then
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
    STAMP_WANTED="$TAG"
else
    # The module orders a nightly against its own stamp by the commit count after the fork's tag. Without a fork tag the
    # stamp is v0.0.0-g<sha> (or v<upstream>-<n>-g<sha>), and two such builds order by their hash text, not by age
    # (test/test_ota_version_order).
    if [[ "$STAMP" =~ ^v[0-9]+\.[0-9]+\.[0-9]+-gaggifree[1-9][0-9]*-[0-9]+-g[0-9a-f]+$ ]]; then
        ok "stamp $STAMP: a build after the fork's release ${STAMP%-*-g*}"
    elif [[ "$STAMP" == *-dirty ]]; then
        tagbad "stamp $STAMP is dirty: commit first, so the stamp names the commit that is published"
    elif [[ "$STAMP" =~ ^v[0-9]+\.[0-9]+\.[0-9]+-gaggifree[1-9][0-9]*$ ]]; then
        tagbad "HEAD is the release $STAMP itself; a nightly is a build after a release (a module on $STAMP would not take it)"
    elif [[ -z "$DESCRIBE" ]]; then
        tagbad "stamp $STAMP: no v* tag is reachable, and untagged builds order by hash text, not by age; publish a release first, or build after one"
    else
        tagbad "stamp $STAMP: the nearest v* tag is not one of the fork's (v<X>.<Y>.<Z>-gaggifree<N>), and such a build reads below every fork release"
    fi
    STAMP_WANTED="$STAMP"
fi

# --- 3. optional build ----------------------------------------------------------------------------------------------------
if [[ $BUILD -eq 1 ]]; then
    if [[ $FAILURES -ne 0 ]]; then
        die "not building: the checks above failed, so the image would carry the wrong version"
    fi
    # A test-fault build (STM32-PORT.md section 11) or any other extra flag must never ride along into a published image.
    [[ -z "${PLATFORMIO_BUILD_FLAGS:-}" ]] || die "PLATFORMIO_BUILD_FLAGS is set ($PLATFORMIO_BUILD_FLAGS); unset it first"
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
    echo "  controller slot builds: scripts/build_controller_images.sh"
    PYTHON="$PYTHON" bash scripts/build_controller_images.sh
    # One run for both: PlatformIO takes its project checksum once per run. A run that adds source files (ca_bundle.c on the
    # first module build of a tree) wipes .pio/build at the next run, which is why the images are copied out below.
    echo "  bootloader and module: ${PIO[*]} run -e $BOOT_ENV -e $DISPLAY_ENV"
    "${PIO[@]}" run -e "$BOOT_ENV" -e "$DISPLAY_ENV"
fi

# --- 4. the module image ----------------------------------------------------------------------------------------------------
echo "==> Module image ($DISPLAY_ENV)"
DISPLAY_BIN="$BUILD_DIR/$DISPLAY_ENV/firmware.bin"
DISPLAY_MAP="$BUILD_DIR/$DISPLAY_ENV/firmware.map"
WEB_BLOB="src/display/webassets/web_ui.bin"
IMAGE_A="$IMAGES_DIR/controller-a.bin"
IMAGE_B="$IMAGES_DIR/controller-b.bin"
IMAGES_HEADER="$IMAGES_DIR/controller_images.h"
IMAGES_OK=0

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
            bad "$WEB_BLOB is $WEB_SIZE byte: that is the empty stub, the module would serve no web UI. Run scripts/build_webui.sh and rebuild"
        else
            ok "$WEB_BLOB is the real bundle ($WEB_SIZE bytes, not the 1-byte stub)"
            if [[ "$WEB_BLOB" -nt "$DISPLAY_BIN" ]]; then
                bad "$WEB_BLOB is newer than $DISPLAY_BIN: the image was linked before the current web UI was built; rebuild"
            else
                ok "image is newer than the web UI bundle"
            fi
            # The link map says how many bytes of web_ui.bin went into the image.
            if [[ -f "$DISPLAY_MAP" ]]; then
                MAP_HEX="$(LC_ALL=C grep -a -E '^ +0x[0-9a-f]+ +0x[0-9a-f]+ .*web_ui_blob\.S\.o[[:space:]]*$' "$DISPLAY_MAP" | awk 'NR==1 {print $2}' || true)"
                if [[ -z "$MAP_HEX" ]]; then
                    bad "no web_ui_blob.S.o contribution in $DISPLAY_MAP: the web UI is not in the image"
                elif [[ "$((MAP_HEX))" -ne "$WEB_SIZE" ]]; then
                    bad "the image holds $((MAP_HEX)) bytes of web UI, $WEB_BLOB has $WEB_SIZE; rebuild"
                else
                    ok "link map: the image embeds all $WEB_SIZE bytes of the web UI bundle"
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
        bad "image does not hold https://github.com/$REPO/releases/ (platformio.ini GM_OTA_RELEASE_URL does not match origin?)"
    fi
    if has_str "$DISPLAY_BIN" "$UPSTREAM_REPO/releases"; then
        bad "image holds upstream's release URL ($UPSTREAM_REPO/releases): it would update from upstream"
    else
        ok "image holds no upstream release URL"
    fi
    if has_cstr "$DISPLAY_BIN" "$DISPLAY_ASSET"; then
        ok "image asks for the asset name $DISPLAY_ASSET"
    else
        bad "image does not hold the asset name $DISPLAY_ASSET (platformio.ini GM_OTA_DISPLAY_FIRMWARE)"
    fi
    if has_cstr "$DISPLAY_BIN" "$STAMP_WANTED"; then
        ok "image is stamped with the version $STAMP_WANTED"
    else
        tagbad "image is not stamped with $STAMP_WANTED (built before the tag, from another commit, dirty, or without tags in the checkout)"
    fi

    # Since SQ-02 the module carries the controller: a module built without the slot builds only warns, and then never
    # updates the BlackPill (T-32, STM32-PORT.md 13.17).
    echo "==> Controller slot builds inside the module image"
    if [[ ! -f "$IMAGES_HEADER" ]] || ! grep -q '^#define GM_CONTROLLER_IMAGE_COUNT 2$' "$IMAGES_HEADER"; then
        bad "the module was built without the controller's slot builds ($IMAGES_HEADER has none): it would never update the BlackPill. Run scripts/build_controller_images.sh, then build the module again (or pass --build)"
    elif ! PAIR="$("$PYTHON" scripts/embed_controller_images.py --dir "$IMAGES_DIR" --check 2>&1)"; then
        bad "$PAIR"
    else
        ok "${PAIR#embed_controller_images: }"
        IMAGES_VERSION="$(sed -n 's/^static const char \*const CONTROLLER_IMAGES_VERSION = "\(.*\)";$/\1/p' "$IMAGES_HEADER")"
        if [[ "$IMAGES_VERSION" == "$STAMP_WANTED" ]]; then
            ok "both slot builds are stamped $STAMP_WANTED"
        else
            tagbad "the slot builds are stamped '$IMAGES_VERSION', not $STAMP_WANTED"
        fi
        if [[ "$IMAGE_A" -nt "$DISPLAY_BIN" || "$IMAGE_B" -nt "$DISPLAY_BIN" ]]; then
            bad "$IMAGES_DIR holds slot builds newer than $DISPLAY_BIN: the module was linked before them; build it again"
        fi
        # The decisive check: both images, byte for byte, inside the file the module downloads.
        if MISSING="$("$PYTHON" - "$DISPLAY_BIN" "$IMAGE_A" "$IMAGE_B" <<'EOF'
import sys
image = open(sys.argv[1], "rb").read()
print(" ".join(path for path in sys.argv[2:] if image.find(open(path, "rb").read()) < 0))
EOF
        )" && [[ -z "$MISSING" ]]; then
            ok "the module image holds both slot builds byte for byte"
            IMAGES_OK=1
        else
            bad "the module image does not hold ${MISSING:-the slot builds}: it was built with other images; build it again"
        fi
    fi
fi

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
    ok "made at staging from $IMAGE_A, the slot A build the module image holds: header (sequence 1, confirmed) and image"
else
    bad "needs the slot A build that the module image holds (see above)"
fi

# --- 6. upstream's workflows must not publish under the fork's release names -------------------------------------------
# upstream's build.yml runs on every pushed v* tag and build-nightly.yml on every push to master; both publish upstream's
# images as releases (build-nightly.yml moves the nightly tag). On the fork they have to stay disabled (T-38).
echo "==> Upstream's publishing workflows on the fork"
PUBLISHERS=()
for wf in .github/workflows/*.yml .github/workflows/*.yaml; do
    [[ -f "$wf" ]] || continue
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
if ! REMOTE_SHA="$(remote_sha "$RELEASE_TAG")"; then
    tagbad "could not read the tags on origin (offline or no access)"
elif [[ $NIGHTLY -eq 0 ]]; then
    if [[ -z "$REMOTE_SHA" ]]; then
        todo "tag $TAG is not on origin yet" "git push origin $TAG"
    elif [[ "$REMOTE_SHA" != "$HEAD_SHA" ]]; then
        tagbad "tag $TAG on origin points at ${REMOTE_SHA:0:10}, not HEAD ${HEAD_SHA:0:10}"
    else
        ok "tag $TAG is on origin at HEAD"
    fi
else
    if [[ "$REMOTE_SHA" == "$HEAD_SHA" ]]; then
        ok "tag $NIGHTLY_TAG is on origin at HEAD"
    else
        if [[ -z "$REMOTE_SHA" ]]; then
            WHERE="is not on origin yet"
        else
            WHERE="on origin points at ${REMOTE_SHA:0:10}, not HEAD ${HEAD_SHA:0:10}"
        fi
        todo "tag $NIGHTLY_TAG $WHERE" "git push --force origin $HEAD_SHA:refs/tags/$NIGHTLY_TAG"
    fi
fi

EXISTING=""
if [[ $GH_OK -eq 1 ]]; then
    EXISTING="$(gh release view "$RELEASE_TAG" --repo "$REPO" --json name --jq .name 2>/dev/null || true)"
    if [[ $NIGHTLY -eq 0 && -n "$EXISTING" ]]; then
        bad "$REPO already has a release $TAG ('$EXISTING'); not overwriting it (delete it in GitHub first if that is what you want)"
    elif [[ $NIGHTLY -eq 1 && -n "$EXISTING" && $DRAFT -eq 1 ]]; then
        bad "--draft would delete the public nightly '$EXISTING' and leave the nightly channel empty until the draft is published; publish without --draft, or delete the nightly in GitHub first if that is what you want"
    elif [[ $NIGHTLY -eq 1 && -n "$EXISTING" ]]; then
        ok "replaces the current nightly release '$EXISTING' (its tag stays)"
    else
        ok "$REPO has no release $RELEASE_TAG yet"
    fi
    if [[ $NIGHTLY -eq 1 ]]; then
        # With immutable releases, the tag of a published release can no longer move: the rolling nightly would be stuck.
        IMMUTABLE="$(gh api "repos/$REPO/immutable-releases" --jq .enabled 2>/dev/null || echo unknown)"
        case "$IMMUTABLE" in
        false) ok "immutable releases are off on $REPO, so the nightly tag can move" ;;
        true) bad "immutable releases are on for $REPO: a published nightly's tag can never move again. Turn them off (repository settings) to use the rolling nightly" ;;
        *) warn "could not read whether immutable releases are on for $REPO" ;;
        esac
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
STAGE="out/fork-release/$RELEASE_TAG"
echo "==> Staging in $STAGE"
rm -rf "$STAGE"
mkdir -p "$STAGE"
cp "$DISPLAY_BIN" "$STAGE/$DISPLAY_ASSET"
cp "$BOOT_BIN" "$STAGE/$BOOT_ASSET"
"$PYTHON" scripts/gm_slot_header.py "$IMAGE_A" --slot 0 -o "$STAGE/$SLOT_A_ASSET" | sed 's/^/  /'
ASSETS=("$DISPLAY_ASSET" "$BOOT_ASSET" "$SLOT_A_ASSET")
if [[ $NIGHTLY -eq 1 ]]; then
    printf '%s\n' "$STAMP" >"$STAGE/$VERSION_ASSET"
    ASSETS+=("$VERSION_ASSET")
    echo "  $VERSION_ASSET: $STAMP"
fi
SUMS="$(cd "$STAGE" && sha256sum "${ASSETS[@]}")"
echo "$SUMS" | sed 's/^/  /'

if [[ -n "$NOTES_FILE" ]]; then
    NOTES="$NOTES_FILE"
else
    NOTES="$STAGE/RELEASE_NOTES.md"
    {
        if [[ $NIGHTLY -eq 1 ]]; then
            echo "Nightly build **$STAMP** of the fork, built from commit \`${HEAD_SHA:0:10}\`. A test build: only a module set to the nightly channel in its update settings installs it."
        else
            echo "Fork release $TAG, built from commit \`${HEAD_SHA:0:10}\`."
        fi
        echo
        echo "| File | Use |"
        echo "|---|---|"
        echo "| \`$DISPLAY_ASSET\` | The ESP32-S3 N16R8 headless module. Its own update (web UI or app) downloads this file from this fork. It carries the BlackPill's controller ($STAMP) and installs it over J1 at the module's next start. |"
        echo "| \`$BOOT_ASSET\` | The BlackPill's bootloader, for the ST-Link only: write it at 0x08000000. Recovery; never sent over the air. |"
        echo "| \`$SLOT_A_ASSET\` | The BlackPill's controller in slot A (header and image), for the ST-Link only: write it at 0x08004000 and erase sector 6 (0x08040000), as \`pio run -e controller-stm32-blackpill-a -t upload\` does. Recovery; never sent over the air. |"
        if [[ $NIGHTLY -eq 1 ]]; then
            echo "| \`$VERSION_ASSET\` | The build's version, which a module on the nightly channel compares with its own. |"
        fi
        echo
        echo "Experimental. The controller switches a mains heater: read STM32-PORT.md, PLAN.md and RELEASES.md in the repository before flashing."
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
DELETE=()
if [[ $NIGHTLY -eq 1 ]]; then
    # Without --cleanup-tag: the nightly tag stays where the owner put it.
    DELETE=(gh release delete "$NIGHTLY_TAG" --repo "$REPO" --yes)
    CMD=(gh release create "$NIGHTLY_TAG" --repo "$REPO" --verify-tag --title "Nightly $STAMP" --notes-file "$NOTES" --prerelease --latest=false)
    [[ $DRAFT -eq 0 ]] || CMD+=(--draft)
else
    CMD=(gh release create "$TAG" --repo "$REPO" --verify-tag --title "$TAG" --notes-file "$NOTES")
    if [[ $DRAFT -eq 1 ]]; then CMD+=(--draft); else CMD+=(--latest); fi
fi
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
        echo "Before the real run, the owner pushes (this script never does):"
        for t in "${TODOS[@]}"; do echo "  $t"; done
    fi
    echo "The commands a real run would execute:"
    if [[ $NIGHTLY -eq 1 ]]; then
        if [[ -n "$EXISTING" ]]; then
            print_cmd "${DELETE[@]}"
        else
            echo "  (only if a nightly release exists by then)"
            print_cmd "${DELETE[@]}"
        fi
    fi
    print_cmd "${CMD[@]}"
    exit 0
fi

[[ -t 0 ]] || die "a real run needs a terminal to ask for confirmation"
if [[ $NIGHTLY -eq 1 ]]; then
    echo "About to replace the nightly pre-release on https://github.com/$REPO with $STAMP${EXISTING:+ (now: '$EXISTING')}$([[ $DRAFT -eq 1 ]] && echo ', as a draft')."
    [[ -z "$EXISTING" ]] || print_cmd "${DELETE[@]}"
else
    echo "About to create release $TAG on https://github.com/$REPO ($([[ $DRAFT -eq 1 ]] && echo draft || echo 'public, marked latest'))."
fi
print_cmd "${CMD[@]}"
read -r -p "Type '$RELEASE_TAG' to publish, anything else cancels: " ANSWER
[[ "$ANSWER" == "$RELEASE_TAG" ]] || die "cancelled"
# The tag may have moved while the prompt was open: read it again right before anything changes on GitHub.
NOW_SHA="$(remote_sha "$RELEASE_TAG")" || die "could not read the tags on origin again; nothing was published"
[[ "$NOW_SHA" == "$HEAD_SHA" ]] ||
    die "tag $RELEASE_TAG on origin now points at ${NOW_SHA:0:10}, not HEAD ${HEAD_SHA:0:10}; nothing was published"
if [[ $NIGHTLY -eq 1 && -n "$EXISTING" ]]; then
    "${DELETE[@]}"
fi
"${CMD[@]}"
echo "==> Done: https://github.com/$REPO/releases/tag/$RELEASE_TAG"
