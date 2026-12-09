#!/usr/bin/env python3
"""Creates, before the first firmware build of a new checkout, the generated source files that the build would create (T-66).

PlatformIO takes a checksum of its configuration and of the NAMES of the .c/.cc/.cpp/.h/.hpp/.s/.S files under src/,
include/ and lib/ when a run starts, and deletes .pio/build, for every env, if it differs from the last run's. In a new
checkout the first build creates such files after that (src/version.h, src/display/webassets/*, lib/OTA/src/ca_bundle.c,
src/display/controllerimages/*), so the second run finds a new list and compiles everything again (LEDGER L-189). With
the files in place from the start, the first run's checksum is the last one.

The files come from the build's own pre: scripts (scripts/auto_firmware_version.py, embed_webui_pre.py, ca_bundle_pre.py
and embed_controller_images_pre.py), through the same code. Only missing files are created, so the real web bundle and
controller images that build_webui.sh and build_controller_images.sh made stay. What this writes is what the build would
write, or, for src/version.h, a placeholder that auto_firmware_version.py replaces first thing in every build: no image
changes.

    python fork/scripts/dev/prepare_checkout.py [--quiet]

Run it once in a new checkout or worktree, before the first build (fork/scripts/dev/sync_master.sh does it for a session's
worktree). It is safe to run at any time. It creates the files of every env, whichever env is built first: the checksum
counts the names under src/ and lib/, not only the env's own.

When a pre: script gains a file under src/, include/ or lib/ that the build creates, create it here too.
Test: python -m unittest discover -s fork/scripts/dev -p "test_prepare_checkout.py"
"""

import argparse
import subprocess
import sys
from pathlib import Path

# This file is fork/scripts/dev/prepare_checkout.py. The generators are upstream's, in scripts/, and the fork's, in
# fork/scripts/build/.
ROOT = Path(__file__).resolve().parents[3]
SCRIPTS = ROOT / "scripts"
FORK_BUILD = ROOT / "fork" / "scripts" / "build"
sys.path.insert(0, str(FORK_BUILD))

import embed_controller_images as embed  # noqa: E402

WEBASSETS = ROOT / "src" / "display" / "webassets"
CONTROLLER_IMAGES = ROOT / "src" / "display" / "controllerimages"
VERSION_H = ROOT / "src" / "version.h"
CA_BUNDLE_C = ROOT / "lib" / "OTA" / "src" / "ca_bundle.c"
CA_ROOTS_PEM = ROOT / "lib" / "OTA" / "certs" / "ca_roots.pem"


def run(script, *args):
    subprocess.run([sys.executable, str(SCRIPTS / script), *map(str, args)], check=True, stdout=subprocess.DEVNULL)


def write_controller_images_files():
    directory = str(CONTROLLER_IMAGES)
    try:
        images = embed.read_pair(directory)
        embed.write_artifacts(directory, images, images[0]["version"] if images else "")
    except ValueError as error:  # an odd pair of images: the module's build says so
        print("prepare_checkout: warning: %s" % error, file=sys.stderr)


def prepare():
    """Creates what is missing; returns the files it created, relative to the checkout."""
    # Each step: the files it makes, and how. It runs only when none of them is there, so a file that is there stays as
    # it is (the build's own pre: script will have its say), and so does a half of a pair.
    steps = [
        # auto_firmware_version.py writes the real one, atomically, at the start of every build.
        ([VERSION_H], lambda: VERSION_H.write_bytes(b"#pragma once\n")),
        # embed_webui_pre.py runs this on every build; it writes only when the content changed.
        ([WEBASSETS / "machine_profile_schema.h"], lambda: run("generate_machine_profile_schema.py")),
        # embed_webui_pre.py: the empty stub, only while there is no bundle (build_webui.sh makes the real one).
        (
            [WEBASSETS / "web_ui_manifest.h", WEBASSETS / "web_ui_blob.S"],
            lambda: run("embed_webui.py", "--out", WEBASSETS, "--stub"),
        ),
        ([CA_BUNDLE_C], lambda: run("gen_ca_bundle.py", CA_ROOTS_PEM, "--out", CA_BUNDLE_C)),
        # embed_controller_images_pre.py: the stub without controller images, else the files for the pair there.
        ([CONTROLLER_IMAGES / embed.HEADER, CONTROLLER_IMAGES / embed.BLOB], write_controller_images_files),
    ]
    created = []
    for outputs, make in steps:
        if not any(path.exists() for path in outputs):
            make()
            created += [path for path in outputs if path.exists()]
    return [path.relative_to(ROOT).as_posix() for path in created]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--quiet", action="store_true", help="say nothing when there was nothing to create")
    args = parser.parse_args()
    try:
        created = prepare()
    except (subprocess.CalledProcessError, OSError) as error:
        print("prepare_checkout: failed: %s" % error, file=sys.stderr)
        return 1
    if created:
        print("prepare_checkout: created %s" % ", ".join(created))
    elif not args.quiet:
        print("prepare_checkout: nothing to create")
    return 0


if __name__ == "__main__":
    sys.exit(main())
