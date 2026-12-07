#!/usr/bin/env bash
set -euo pipefail

# Publish a release on THIS FORK (the `origin` remote) with the two firmware files this fork ships:
#   display-headless-n16r8-firmware.bin     the ESP32-S3 N16R8 module's image; its web UI update downloads this exact name
#   controller-stm32-blackpill-firmware.bin the BlackPill's firmware.bin, for manual DFU flashing only (never fetched over the air)
# It builds nothing unless asked (--build), checks that the files really are the tagged, clean commit's, and then runs
# `gh release create` against origin. With --dry-run it prints that command instead and publishes nothing.
# Scheme, reasons and the owner's steps: RELEASES.md. Not for upstream: the target is read from `git remote get-url origin`,
# and a target of jniebuhr/gaggimate is refused. scripts/release.sh is upstream's one-off script and is not used here.

usage() {
    cat <<'EOF'
Usage: scripts/release_fork.sh [options] <tag>

  <tag>                 v<X>.<Y>.<Z>-gaggifree<N>: upstream's release X.Y.Z, the owner's build N,
                        for example v1.10.0-gaggifree1 (RELEASES.md section 2)

Checks, then stages the two assets in out/fork-release/<tag>/ and runs `gh release create` on origin.
Run it from the tagged commit with a clean tree, after `git push origin <branch> <tag>` (the release uses the tag
that is already on origin, so nothing is created implicitly). Nothing is pushed or tagged by this script.

Options:
  --dry-run             Run every check, stage the files and print the gh command; publish nothing.
  --ignore-tag-state    Dry run only. Report as warnings: no such tag, HEAD is not the tag, dirty tree, tag not on origin,
                        image not stamped with the tag. For looking at the rest before a tag exists.
  --build               Build both images first (web UI, then PlatformIO). Default: use the existing .pio/build.
  --skip-web            With --build: do not rebuild the web UI; use src/display/webassets/ as it is.
  --build-dir DIR       Where PlatformIO put its output (default .pio/build).
  --notes-file FILE     Release notes (default: a generated text with commit, sizes and SHA-256).
  --draft               Create a draft, visible only to the owner until published in the GitHub UI. A draft is not
                        "latest", so the module does not see it yet.
  -h, --help            This help.

A real run asks you to type the tag before it publishes, and refuses to run without a terminal.
EOF
}

die() {
    echo "release_fork.sh: $*" >&2
    exit 1
}

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

DISPLAY_ENV="display-headless-n16r8"
CONTROLLER_ENV="controller-stm32-blackpill"
DISPLAY_ASSET="display-headless-n16r8-firmware.bin"
CONTROLLER_ASSET="controller-stm32-blackpill-firmware.bin"
UPSTREAM_REPO="jniebuhr/gaggimate"

TAG=""
DRY_RUN=0
IGNORE_TAG_STATE=0
BUILD=0
SKIP_WEB=0
DRAFT=0
BUILD_DIR=".pio/build"
NOTES_FILE=""

while [[ $# -gt 0 ]]; do
    case "$1" in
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

[[ -n "$TAG" ]] || {
    usage >&2
    exit 1
}
[[ $IGNORE_TAG_STATE -eq 0 || $DRY_RUN -eq 1 ]] || die "--ignore-tag-state is only allowed together with --dry-run"
[[ $SKIP_WEB -eq 0 || $BUILD -eq 1 ]] || die "--skip-web only makes sense with --build"
[[ -z "$NOTES_FILE" || -f "$NOTES_FILE" ]] || die "notes file not found: $NOTES_FILE"

cd "$ROOT"

FAILURES=0
WARNINGS=0
ok() { echo "  ok    $*"; }
bad() { echo "  FAIL  $*"; FAILURES=$((FAILURES + 1)); }
# A check about the tag or the commit: a warning under --ignore-tag-state, a failure otherwise.
tagbad() {
    if [[ $IGNORE_TAG_STATE -eq 1 ]]; then
        echo "  WARN  $* (ignored: --ignore-tag-state)"
        WARNINGS=$((WARNINGS + 1))
    else
        bad "$*"
    fi
}
fsize() { wc -c <"$1" | tr -d '[:space:]'; }
# grep a binary for a fixed string, or for a fixed string followed by a NUL byte (a whole C string).
has_str() { LC_ALL=C grep -a -q -F -- "$2" "$1"; }
has_cstr() { LC_ALL=C grep -a -q -P -- "$(sed 's/[.]/\\./g' <<<"$2")\\x00" "$1"; }

# --- 1. the tag name and the target repository (never upstream) --------------------------------------------------------
echo "==> Tag and target"
# No dot after "gaggifree": the module's version parser splits on dots and would read -gaggifree.1 and -gaggifree.2 as equal.
[[ "$TAG" =~ ^v[0-9]+\.[0-9]+\.[0-9]+-gaggifree[1-9][0-9]*$ ]] ||
    die "'$TAG' does not match the fork's scheme v<X>.<Y>.<Z>-gaggifree<N>, for example v1.10.0-gaggifree1 (RELEASES.md section 2)"
ok "tag name $TAG follows the scheme"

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

# --- 2. the tag and the commit ----------------------------------------------------------------------------------------
echo "==> Tag state (the release must be the tagged, clean commit)"
TAG_SHA="$(git rev-parse -q --verify "refs/tags/${TAG}^{commit}" || true)"
if [[ -z "$TAG_SHA" ]]; then
    tagbad "tag $TAG does not exist locally; create it on the commit to release: git tag -a $TAG -m \"$TAG\""
elif [[ "$TAG_SHA" != "$HEAD_SHA" ]]; then
    tagbad "tag $TAG points at ${TAG_SHA:0:10}, HEAD is ${HEAD_SHA:0:10}; check out the tagged commit"
else
    ok "tag $TAG points at HEAD"
fi

if [[ -n "$(git status --porcelain --untracked-files=no)" ]]; then
    tagbad "working tree has uncommitted changes to tracked files"
else
    ok "working tree clean (tracked files)"
fi

DESCRIBE="$(git describe --tags --dirty --match 'v*' 2>/dev/null || true)"
if [[ "$DESCRIBE" == "$TAG" ]]; then
    ok "git describe --tags --dirty --match 'v*' prints exactly $TAG"
else
    tagbad "git describe prints '${DESCRIBE:-nothing (no v* tag reachable)}', not $TAG; the build would stamp that version"
fi

if REMOTE_TAGS="$(git ls-remote --tags origin "refs/tags/${TAG}" "refs/tags/${TAG}^{}" 2>/dev/null)"; then
    REMOTE_SHA="$(awk '/\^\{\}$/ {print $1}' <<<"$REMOTE_TAGS")"
    [[ -n "$REMOTE_SHA" ]] || REMOTE_SHA="$(awk 'NR==1 {print $1}' <<<"$REMOTE_TAGS")"
    if [[ -z "$REMOTE_SHA" ]]; then
        tagbad "tag $TAG is not on origin ($REPO); push it first: git push origin $TAG (and the branch, so the commit exists there)"
    elif [[ "$REMOTE_SHA" != "$HEAD_SHA" ]]; then
        tagbad "tag $TAG on origin points at ${REMOTE_SHA:0:10}, not HEAD ${HEAD_SHA:0:10}"
    else
        ok "tag $TAG is on origin at HEAD"
    fi
else
    tagbad "could not read the tags on origin (offline or no access)"
fi

# --- 3. optional build ------------------------------------------------------------------------------------------------
if [[ $BUILD -eq 1 ]]; then
    if [[ $FAILURES -ne 0 ]]; then
        die "not building: the tag checks above failed, so the image would carry the wrong version"
    fi
    echo "==> Build"
    PIO=()
    if command -v pio >/dev/null 2>&1; then PIO=(pio)
    elif command -v platformio >/dev/null 2>&1; then PIO=(platformio)
    elif command -v python >/dev/null 2>&1 && python -m platformio --version >/dev/null 2>&1; then PIO=(python -m platformio)
    elif command -v python3 >/dev/null 2>&1 && python3 -m platformio --version >/dev/null 2>&1; then PIO=(python3 -m platformio)
    fi
    [[ ${#PIO[@]} -gt 0 ]] || die "PlatformIO not found (tried pio, platformio, python -m platformio)"
    export PYTHONUTF8=1
    if [[ $SKIP_WEB -eq 0 ]]; then
        echo "  web UI: scripts/build_webui.sh"
        bash scripts/build_webui.sh
    fi
    echo "  firmware: ${PIO[*]} run -e $DISPLAY_ENV -e $CONTROLLER_ENV"
    "${PIO[@]}" run -e "$DISPLAY_ENV" -e "$CONTROLLER_ENV"
fi

# --- 4. the two binaries ----------------------------------------------------------------------------------------------
echo "==> Display image ($DISPLAY_ENV)"
DISPLAY_BIN="$BUILD_DIR/$DISPLAY_ENV/firmware.bin"
DISPLAY_MAP="$BUILD_DIR/$DISPLAY_ENV/firmware.map"
WEB_BLOB="src/display/webassets/web_ui.bin"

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
    if has_cstr "$DISPLAY_BIN" "$TAG"; then
        ok "image is stamped with the version $TAG"
    else
        tagbad "image is not stamped with $TAG (built before the tag, from another commit, dirty, or without tags in the checkout)"
    fi
fi

echo "==> Controller image ($CONTROLLER_ENV)"
CONTROLLER_BIN="$BUILD_DIR/$CONTROLLER_ENV/firmware.bin"
if [[ ! -f "$CONTROLLER_BIN" ]]; then
    bad "$CONTROLLER_BIN not found; build it (python -m platformio run -e $CONTROLLER_ENV) or pass --build"
else
    CSIZE="$(fsize "$CONTROLLER_BIN")"
    ok "$CONTROLLER_BIN, $CSIZE bytes"
    if [[ "$CSIZE" -lt 4096 || "$CSIZE" -gt 524288 ]]; then
        bad "size $CSIZE is outside 4 KiB..512 KiB (the STM32F411CE has 512 KiB of flash)"
    else
        ok "fits the 512 KiB flash"
    fi
    # Cortex-M vector table: word 0 = initial stack pointer (RAM, 0x2000_0000..0x2002_0000), word 1 = reset vector (flash 0x0800_xxxx, Thumb bit set).
    read -r B0 B1 B2 B3 B4 B5 B6 B7 < <(od -An -tx1 -N8 "$CONTROLLER_BIN")
    SP=$((16#$B3$B2$B1$B0))
    RESET=$((16#$B7$B6$B5$B4))
    if [[ $SP -ge $((16#20000000)) && $SP -le $((16#20020000)) && $((RESET >> 24)) -eq 8 && $((RESET & 1)) -eq 1 ]]; then
        printf '  ok    vector table: stack pointer 0x%08x, reset vector 0x%08x\n' "$SP" "$RESET"
    else
        printf '  FAIL  not a Cortex-M image for the STM32F411: stack pointer 0x%08x, reset vector 0x%08x\n' "$SP" "$RESET"
        FAILURES=$((FAILURES + 1))
    fi
fi

if [[ $FAILURES -ne 0 ]]; then
    echo
    echo "release_fork.sh: $FAILURES check(s) failed; nothing staged, nothing published." >&2
    exit 1
fi

# --- 5. stage the assets and the notes --------------------------------------------------------------------------------
STAGE="out/fork-release/$TAG"
echo "==> Staging in $STAGE"
rm -rf "$STAGE"
mkdir -p "$STAGE"
cp "$DISPLAY_BIN" "$STAGE/$DISPLAY_ASSET"
cp "$CONTROLLER_BIN" "$STAGE/$CONTROLLER_ASSET"
SUMS="$(cd "$STAGE" && sha256sum "$DISPLAY_ASSET" "$CONTROLLER_ASSET")"
echo "$SUMS" | sed 's/^/  /'

if [[ -n "$NOTES_FILE" ]]; then
    NOTES="$NOTES_FILE"
else
    NOTES="$STAGE/RELEASE_NOTES.md"
    {
        echo "Fork release $TAG, built from commit \`${HEAD_SHA:0:10}\`."
        echo
        echo "| File | Use |"
        echo "|---|---|"
        echo "| \`$DISPLAY_ASSET\` | The ESP32-S3 N16R8 headless module. The module's own web UI update downloads this file from this fork. |"
        echo "| \`$CONTROLLER_ASSET\` | The STM32F411 BlackPill controller, for manual DFU flashing only (raw binary at 0x08000000). It is never offered over the air. |"
        echo
        echo "Experimental. The controller firmware switches a mains heater: read STM32-PORT.md, PLAN.md and RELEASES.md in the repository before flashing."
        echo "Licence: CC BY-NC-SA 4.0, as GaggiMate."
        echo
        echo "SHA-256:"
        echo
        echo '```'
        echo "$SUMS"
        echo '```'
    } >"$NOTES"
fi

# --- 6. the publish command -------------------------------------------------------------------------------------------
CMD=(gh release create "$TAG" --repo "$REPO" --verify-tag --title "$TAG" --notes-file "$NOTES")
if [[ $DRAFT -eq 1 ]]; then CMD+=(--draft); else CMD+=(--latest); fi
CMD+=("$STAGE/$DISPLAY_ASSET" "$STAGE/$CONTROLLER_ASSET")

echo
if [[ $DRY_RUN -eq 1 ]]; then
    echo "==> DRY RUN: nothing is published. Warnings: $WARNINGS. The command a real run would execute:"
    printf '  '
    printf '%q ' "${CMD[@]}"
    echo
    exit 0
fi

command -v gh >/dev/null 2>&1 || die "GitHub CLI (gh) not found"
gh auth status >/dev/null 2>&1 || die "gh is not authenticated (run: gh auth login)"
if gh release view "$TAG" --repo "$REPO" >/dev/null 2>&1; then
    die "$REPO already has a release $TAG; not overwriting it (delete it in GitHub first if that is what you want)"
fi
[[ -t 0 ]] || die "a real run needs a terminal to ask for confirmation"
echo "About to create release $TAG on https://github.com/$REPO ($( [[ $DRAFT -eq 1 ]] && echo draft || echo 'public, marked latest' ))."
printf '  '
printf '%q ' "${CMD[@]}"
echo
read -r -p "Type the tag ($TAG) to publish, anything else cancels: " ANSWER
[[ "$ANSWER" == "$TAG" ]] || die "cancelled"
"${CMD[@]}"
echo "==> Done: https://github.com/$REPO/releases/tag/$TAG"
