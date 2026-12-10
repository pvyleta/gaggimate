#!/usr/bin/env python3
"""Says whether installing a build on the machine needs the owner's yes (AGENTS.md hard rule 5, D-T80-1).

An agent may install a test build or a release of the fork on its own only when the build leaves alone what switches the
heater, the pump or the valve: the controller, the J1 link and the module's process code. Whether it does is read from
the diff between the build the machine runs and the one to install, not judged.

    python fork/scripts/dev/install_needs_owner.py <running tag> <new tag>

`python fork/scripts/bench/gm.py update` with no tag shows the tag the machine runs. Exit status: 0 the owner's yes is not
needed; 1 it is (the files that decide it are printed); 2 the diff cannot be made, for example because a tag cannot be
fetched, which also means: ask the owner.
"""

import subprocess
import sys

# What switches the heater, the pump or the valve, as git pathspecs from the checkout's root.
PATHS = (
    "lib/GaggiMateController",
    "lib/NanoPbComm",
    "lib/NayrodPID",
    "src/controller",
    "fork/stm32",
    "fork/scripts/build/stm32_sources.py",
    "platformio.ini",
    "fork/platformio.ini",
    "src/display/core/process",
    "src/display/core/Controller.*",
    "fork/display/ControllerSlots.*",
    "fork/display/StartupModeHold.h",
    "fork/lib/gm_j1",
    "fork/lib/gm_hooks",
    "src/display/core/ButtonHandler.*",
    "src/display/core/SwitchResync.h",
    "src/display/plugins/BoilerFillPlugin.cpp",
    # The same code at its places before the moves under fork/ (#210, #232), for a build from before them.
    "src/display/core/ControllerSlots.*",
    "src/display/core/StartupModeHold.h",
    "ports/stm32",
    "src/stm32_bootloader",
    "scripts/stm32_sources.py",
)


def git(*args):
    return subprocess.run(["git", *args], capture_output=True, text=True, encoding="utf-8")


def gated_files(running, new):
    """The files between two commits that decide it, or None if git cannot tell."""
    # :(top) anchors each path at the checkout's root: from a subfolder, a plain path would match nothing there and
    # the gate would wave a controller change through.
    diff = git("diff", "--name-only", running, new, "--", *(":(top)" + path for path in PATHS))
    if diff.returncode != 0:
        return None
    return [line for line in diff.stdout.splitlines() if line]


def known_tags():
    """The tag names this checkout and origin have. The arguments are looked up here, and git only ever gets a name from
    this list, so nothing typed on the command line (an option above all) reaches git."""
    names = set(git("tag", "--list").stdout.split())
    remote = git("ls-remote", "--tags", "origin")
    if remote.returncode == 0:
        for line in remote.stdout.splitlines():
            ref = line.split("\t")[-1]
            if ref.startswith("refs/tags/"):
                names.add(ref[len("refs/tags/"):].removesuffix("^{}"))
    return names


def main(argv):
    if len(argv) != 3:
        print(__doc__.strip().split("\n\n")[1], file=sys.stderr)
        return 2
    tags = known_tags()
    found = [next((tag for tag in tags if tag == arg), None) for arg in argv[1:]]
    if None in found:
        print("install_needs_owner: give two existing tag names, such as v1.10.0-g1a2b3c4: ask the owner",
              file=sys.stderr)
        return 2
    running, new = found
    # The clone is shallow, so the tags may be missing here; a failed fetch is fine when they are already here.
    git("fetch", "--quiet", "origin", "tag", running, "tag", new)
    files = gated_files(running, new)
    if files is None:
        print(f"install_needs_owner: cannot compare {running} with {new}: ask the owner", file=sys.stderr)
        return 2
    if files:
        print(f"Ask the owner first: {new} changes what switches the heater, pump or valve:")
        print("\n".join("  " + name for name in files))
        return 1
    print(f"No owner's yes needed: {new} leaves the controller, the J1 link and the process code as {running} has them.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
