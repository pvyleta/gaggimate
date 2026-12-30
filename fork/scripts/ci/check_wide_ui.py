"""Checks that the wide display's generated UI code shares with upstream's round one what both must share (ADR 47).

    python3 fork/scripts/ci/check_wide_ui.py

The wide build compiles upstream's DefaultUI.cpp and actions.cpp against fork/ui-wide/eez/, while every other file that
includes DefaultUI.h still sees src/display/ui/default/eez/. So the two sets must declare the same screens, variables,
action handlers and native types, or the program would hold two meanings for one name. The widgets (objects_t) and
their layout may differ. Exits 1 and names the difference when they do not match.
"""

import difflib
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
ROUND = os.path.join(ROOT, "src", "display", "ui", "default", "eez")
WIDE = os.path.join(ROOT, "fork", "ui-wide", "eez")

# Whole files that must match, and the parts of screens.h that must.
SAME_FILES = ["actions.h", "vars.h", "structs.h"]
SCREENS_ENUM = re.compile(r"enum ScreensEnum \{.*?\};", re.S)


def read(folder, name):
    with open(os.path.join(folder, name), encoding="utf-8") as f:
        return f.read()


def differs(name, round_text, wide_text):
    if round_text == wide_text:
        return False
    diff = difflib.unified_diff(round_text.splitlines(), wide_text.splitlines(), f"round/{name}", f"wide/{name}",
                                lineterm="", n=1)
    print("\n".join(list(diff)[:40]))
    return True


def main(round_dir=ROUND, wide_dir=WIDE):
    failed = False
    for name in SAME_FILES:
        failed |= differs(name, read(round_dir, name), read(wide_dir, name))
    round_enum = SCREENS_ENUM.search(read(round_dir, "screens.h"))
    wide_enum = SCREENS_ENUM.search(read(wide_dir, "screens.h"))
    if not round_enum or not wide_enum:
        print("check_wide_ui.py: no enum ScreensEnum in screens.h")
        failed = True
    else:
        failed |= differs("screens.h (enum ScreensEnum)", round_enum.group(0), wide_enum.group(0))
    if failed:
        print("check_wide_ui.py: the wide UI no longer matches the round one; carry upstream's change into "
              "fork/ui-wide/gaggimate-wide.eez-project and run fork/scripts/dev/build_wide_ui.sh")
        return 1
    print("check_wide_ui.py: the wide and round UI declare the same screens, variables and actions")
    return 0


if __name__ == "__main__":
    sys.exit(main())
