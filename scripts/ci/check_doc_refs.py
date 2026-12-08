#!/usr/bin/env python3
"""Finds the fork's private documentation IDs in source files.

The fork's docs number their facts, risks, decisions, questions, task cards and side quests. A bare number in a source
file tells a reader of the code nothing. A comment has to explain itself, and may name an ID only on a line that also
points at the document under docs/fork/ that explains it.

    python scripts/ci/check_doc_refs.py            exit 1 if there are findings
    REPORT_ONLY=1 python scripts/ci/check_doc_refs.py    report them, exit 0
"""

import os
import re
import subprocess
import sys

ID = re.compile(r"(?<![A-Za-z0-9_-])(?:L-\d{3}|(?:T|R|D|Q|SQ)-\d{2})(?![A-Za-z0-9_])")
ALLOWED_POINTER = "docs/fork/"
SUFFIXES = (
    ".c", ".cpp", ".h", ".hpp", ".s", ".ld", ".proto", ".options", ".py", ".sh", ".tcl", ".ini", ".properties",
    ".js", ".jsx", ".mjs", ".cjs", ".ts", ".tsx", ".yml", ".yaml",
)  # fmt: skip
SKIPPED_FOLDERS = ("docs/", "src/display/ui/", "pcb/", "eez-ui/")


def source_files():
    listing = subprocess.run(["git", "ls-files", "-z"], check=True, stdout=subprocess.PIPE).stdout.decode("utf-8")
    for path in listing.split("\0"):
        if path.lower().endswith(SUFFIXES) and not path.startswith(SKIPPED_FOLDERS):
            yield path


def findings(path):
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for number, line in enumerate(f, 1):
            ids = ID.findall(line)
            if ids and ALLOWED_POINTER not in line:
                yield number, ids


def main():
    root = subprocess.run(["git", "rev-parse", "--show-toplevel"], check=True, stdout=subprocess.PIPE, text=True)
    os.chdir(root.stdout.strip())

    found = {}
    for path in source_files():
        lines = list(findings(path))
        if lines:
            found[path] = lines

    total = sum(len(lines) for lines in found.values())
    report = ["## Private documentation IDs in source files", ""]
    if not found:
        report.append("None.")
    else:
        report.append("%d lines in %d files. Explain the point in the comment, or point at the file under %s." % (
            total, len(found), ALLOWED_POINTER))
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
        print("::warning title=doc-refs::%d lines name a private ID (report only); see the job summary." % total)
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
