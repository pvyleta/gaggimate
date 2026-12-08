#!/usr/bin/env python3
"""Finds IDs in source files that name nothing in the fork's docs.

The fork's docs number their facts (L-NNN), risks (R-NN), decisions (D-NN), questions (Q-NN), task cards (T-NN) and side
quests (SQ-NN). A comment explains why in its own words and may name such an ID as a pointer to the detail behind it
(AGENTS.md hard rule 9, LEDGER D-18). This check flags an ID that the docs do not define: a typo, or a dead reference.

An ID counts as defined when a tracked Markdown file has a table row that starts with it (`| L-180 |`, `| T-57 |`), a
heading that starts with it (`### T-57 ...`), both at the start of the line, or, for a side quest, a file named after it
(`SQ-05-....md`). Indented lines and lines inside fenced code blocks, at any indentation, are examples, not definitions.

    python scripts/ci/check_doc_refs.py            exit 1 if there are findings
    REPORT_ONLY=1 python scripts/ci/check_doc_refs.py    report them, exit 0
"""

import os
import re
import subprocess
import sys

ID = re.compile(r"(?<![A-Za-z0-9_-])(?:L-\d{3,4}|(?:T|R|D|Q|SQ)-\d{2,3})(?![A-Za-z0-9_])")
DEFINITION = re.compile(r"^(?:\|\s*|#{1,6}\s+)((?:L-\d{3,4}|(?:T|R|D|Q|SQ)-\d{2,3}))(?![A-Za-z0-9_])")
SIDE_QUEST_FILE = re.compile(r"(?:^|/)(SQ-\d{2,3})-[^/]*\.md$")
FENCE = re.compile(r"^[ \t]*(`{3,}|~{3,})")
SUFFIXES = (
    ".c", ".cpp", ".h", ".hpp", ".s", ".ld", ".proto", ".options", ".py", ".sh", ".tcl", ".ini", ".properties",
    ".js", ".jsx", ".mjs", ".cjs", ".ts", ".tsx", ".yml", ".yaml",
)  # fmt: skip
SKIPPED_FOLDERS = ("docs/", "src/display/ui/", "pcb/", "eez-ui/")


def tracked_files():
    listing = subprocess.run(["git", "ls-files", "-z"], check=True, stdout=subprocess.PIPE).stdout.decode("utf-8")
    return [path for path in listing.split("\0") if path]


def defined_ids(paths):
    defined = set()
    for path in paths:
        if not path.lower().endswith(".md"):
            continue
        try:
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                lines = f.readlines()
        except OSError:
            continue  # a tracked link whose target is missing defines nothing, not even by its name
        name = SIDE_QUEST_FILE.search(path)
        if name:
            defined.add(name.group(1))
        fence = None  # the opening fence of the code block we are in: an example there is not a definition
        held = set()  # what would be a definition inside that block
        for line in lines:
            match = DEFINITION.match(line)
            if fence is None:
                opening = FENCE.match(line)
                if opening:
                    fence = opening.group(1)
                elif match:
                    defined.add(match.group(1))
            elif closes(line, fence):
                fence, held = None, set()
            elif match:
                held.add(match.group(1))
        # A fence that never closes was most likely a fence-like line in an example, not a block running to the end:
        # count what followed it, so a misread line cannot hide real definitions.
        defined |= held
    return defined


def closes(line, fence):
    """CommonMark: a closing fence uses the opener's character, at least as many of them, and nothing else."""
    match = FENCE.match(line)
    if not match or line[match.end() :].strip():
        return False
    marker = match.group(1)
    return marker[0] == fence[0] and len(marker) >= len(fence)


def source_files(paths):
    for path in paths:
        if path.lower().endswith(SUFFIXES) and not path.startswith(SKIPPED_FOLDERS):
            yield path


def findings(path, defined):
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for number, line in enumerate(f, 1):
            unknown = [i for i in ID.findall(line) if i not in defined]
            if unknown:
                yield number, unknown


def main():
    root = subprocess.run(["git", "rev-parse", "--show-toplevel"], check=True, stdout=subprocess.PIPE, text=True)
    os.chdir(root.stdout.strip())

    paths = tracked_files()
    defined = defined_ids(paths)
    found = {}
    for path in source_files(paths):
        lines = list(findings(path, defined))
        if lines:
            found[path] = lines

    total = sum(len(lines) for lines in found.values())
    report = ["## IDs in source files that the docs do not define", ""]
    if not found:
        report.append("None (%d IDs defined in the docs)." % len(defined))
    else:
        report.append("%d lines in %d files. Fix the ID, or define it in the docs." % (total, len(found)))
        report += ["", "| file | lines | IDs |", "|---|---|---|"]
        for path, lines in sorted(found.items()):
            ids = sorted({i for _, line_ids in lines for i in line_ids})
            report.append("| `%s` | %s | %s |" % (path, ", ".join(str(n) for n, _ in lines), ", ".join(ids)))
    text = "\n".join(report) + "\n"
    print(text, end="")
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write(text)

    if not found:
        return 0
    if os.environ.get("REPORT_ONLY") == "1":
        print("::warning title=doc-refs::%d lines name an ID the docs do not define (report only)." % total)
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
