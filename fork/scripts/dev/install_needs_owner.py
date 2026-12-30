#!/usr/bin/env python3
"""Says whether installing a build on the machine needs the owner's yes (AGENTS.md hard rule 5, D-T80-1).

An agent may install a test build or a release of the fork on its own only when the build leaves alone what switches the
heater, the pump or the valve: the controller, the J1 link, and the display firmware's code that sets the boiler's
target, starts a process or drives the link. Whether it does is read from the diffs between the builds the machine runs
and the one to install, not judged.

    python fork/scripts/dev/install_needs_owner.py <module> <controller> <new tag>

<module> and <controller> are the two values that `python fork/scripts/bench/gm.py update` with no tag prints as "module"
and "controller". They differ when the BlackPill kept or went back to another build than the module's (a rejected trial,
a controller flashed over the ST-Link); then a controller version that is no tag means: ask the owner. Exit status: 0 the
owner's yes is not needed; 1 it is (the files that decide it are printed); 2 the diff cannot be made, for example because
a tag cannot be fetched or the controller runs an untagged build, which also means: ask the owner.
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
    # The build scripts decide which bytes the module embeds and sends to the BlackPill, and how they are stamped.
    "fork/scripts/build",
    "scripts/auto_firmware_version.py",
    # Linked into the controller too (GearpumpAddon.h includes MCP4725.h from here).
    "lib/overrides",
    "platformio.ini",
    "fork/platformio.ini",
    "src/display/core/process",
    "src/display/core/Controller.*",
    "fork/display/ControllerSlots.*",
    "fork/display/StartupModeHold.h",
    # Sets the boiler setpoint while the boost warm-up runs (ADR 50).
    "fork/display/GroupWarmup.h",
    # Starts and ends the pump run that cools the boiler (#470).
    "fork/display/BrewGuard.h",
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
    "scripts/build_controller_images.sh",
    "scripts/embed_controller_images*",
    "scripts/gm_slot_header.py",
    "scripts/stm32_slot_image.py",
    "scripts/stm32_bootloader_build.py",
    # The fork's own display code sets the boiler setpoint (ScaledTempOffset.h) and the heater-rise window
    # (ProfileBoilerStep.h). Gated as a whole, so that a new file here is covered without an entry of its own.
    "fork/display",
    # The wide display's J1 pins and their idle level.
    "fork/wide",
    # The screens and actions that turn a touch into a start, as ButtonHandler does for a switch.
    "fork/ui-wide",
    "src/display/ui/default/DefaultUI.*",
    "src/display/ui/default/eez/actions.cpp",
    # Switches the machine to Brew on a schedule, so the heater comes on with nobody there.
    "src/display/plugins/AutoWakeupPlugin.*",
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


def usage():
    """The command line and what its arguments are, from the docstring above."""
    return "\n\n".join(__doc__.strip().split("\n\n")[2:4])


def main(argv):
    if len(argv) == 3:
        # One running version for two boards, which can run different builds: one tag can wave a controller change
        # through, so refuse it rather than guess which board it names.
        print("install_needs_owner: give both running versions, the module's and the controller's, then the new tag:",
              file=sys.stderr)
        print(usage(), file=sys.stderr)
        return 2
    if len(argv) != 4:
        print(usage(), file=sys.stderr)
        return 2
    tags = known_tags()
    module, controller, new = (next((tag for tag in tags if tag == arg), None) for arg in argv[1:])
    if module is None or new is None:
        print("install_needs_owner: give existing tag names, such as v1.10.0-g1a2b3c4: ask the owner", file=sys.stderr)
        return 2
    if controller is None:
        # An untagged controller build (over USB or the ST-Link) has no tree to compare with.
        print(f"install_needs_owner: the controller runs {argv[2]!r}, which is no tag: ask the owner", file=sys.stderr)
        return 2
    running = [module] if controller == module else [module, controller]
    # The clone is shallow, so the tags may be missing here; a failed fetch is fine when they are already here.
    git("fetch", "--quiet", "origin", *(word for tag in (*running, new) for word in ("tag", tag)))
    files = []
    for tag in running:
        found = gated_files(tag, new)
        if found is None:
            print(f"install_needs_owner: cannot compare {tag} with {new}: ask the owner", file=sys.stderr)
            return 2
        files += [name for name in found if name not in files]
    if files:
        print(f"Ask the owner first: {new} changes what switches the heater, pump or valve:")
        print("\n".join("  " + name for name in files))
        return 1
    held = f"{module} has them" if len(running) == 1 else f"{module} and {controller} have them"
    print(f"No owner's yes needed: {new} leaves what switches the heater, pump or valve as {held}.")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
