#!/usr/bin/env python3
"""Finds IDs in source files that name nothing in the fork's docs, and ledger entries or cards filed in the wrong place.

The fork's docs number their facts (L-NNN), risks (R-NN), decisions (D-NN), questions (Q-NN), task cards (T-NN) and side
quests (SQ-NN). A new fact, risk, decision or question is numbered within the card that adds it (`L-T<card>-<n>`, such as
the first fact of card 74), so two pull requests never pick the same number (D-T74-1). A comment explains why in its own words and may name such an ID
as a pointer to the detail behind it (AGENTS.md hard rule 9, LEDGER D-18). This check flags an ID that the docs do not
define: a typo, or a dead reference.

An ID counts as defined where a reader of the rendered docs sees it defined: a heading that starts with it
(`### T-57 ...`), the first cell of a table body row (`| L-180 | ... |`), or a file named after it: a ledger entry
(`docs/fork/ledger/L-180.md`), a card (`docs/fork/tasks/T-57.md`) or a side quest (`SQ-05-....md`). The docs are read with markdown-it-py, a
CommonMark parser with tables (scripts/ci/doc-refs-requirements.txt), so code blocks, HTML comments and HTML blocks never
define anything.

Every entry is a file of its own, so that pull requests running side by side add files instead of rows at the same spot
(D-T74-1). The check also flags a file in `docs/fork/ledger/` or `docs/fork/tasks/` whose name is not an ID of that folder's kinds or whose
first heading does not start with that ID, and an entry or card that docs/fork/LEDGER.md or docs/fork/TASKS.md defines
again.

It also follows the relative links of the fork's own Markdown files (LINK_CHECKED) and flags one whose target is no
tracked file or folder: the docs moved to `docs/fork/` once (T-40), and a link that still names the old place would
otherwise surface only when a reader clicks it.

A source line that holds something shaped like an ID but is not a reference (a literal, a part number) is skipped when it
also carries the marker `doc-refs: ignore`.

    python -m pip install --require-hashes -r scripts/ci/doc-refs-requirements.txt
    python scripts/ci/check_doc_refs.py            exit 1 if there are findings
    REPORT_ONLY=1 python scripts/ci/check_doc_refs.py    report them, exit 0
"""

import os
import re
import posixpath
import subprocess
import sys
from urllib.parse import unquote

from markdown_it import MarkdownIt

ID_PATTERN = r"(?:(?:L|R|D|Q)-T\d{2,3}-\d{1,3}|L-\d{3,4}|(?:T|R|D|Q|SQ)-\d{2,3})(?![A-Za-z0-9_])"
ID = re.compile(r"(?<![A-Za-z0-9_-])" + ID_PATTERN)
LEADING_ID = re.compile(r"\s*(" + ID_PATTERN + ")")
SIDE_QUEST_FILE = re.compile(r"(?:^|/)(SQ-\d{2,3})-[^/]*\.md$")
# The folder that holds each kind of entry, one file per ID. A README there describes the folder and is not an entry.
ENTRY_FOLDERS = {"docs/fork/ledger/": ("L", "R", "D", "Q"), "docs/fork/tasks/": ("T",)}
FOLDER_README = "README.md"
# The files the entries were split out of (D-T74-1). An entry defined there again would be a second copy that drifts.
OLD_HOMES = ("docs/fork/LEDGER.md", "docs/fork/TASKS.md")
# The Markdown files whose relative links are followed: the fork's own docs. Upstream's files are left out, so that a merge
# from upstream is never held up by a link of theirs.
LINK_CHECKED = ("docs/fork/", "sim-stm32/", "scripts/bench/", "ports/", "AGENTS.md", "CLAUDE.md", "UPSTREAM.md")
URL_SCHEME = re.compile(r"^[A-Za-z][A-Za-z0-9+.-]*:")
IGNORE_MARKER = "doc-refs: ignore"
SUFFIXES = (
    ".c", ".cpp", ".h", ".hpp", ".s", ".ld", ".proto", ".options", ".py", ".sh", ".tcl", ".ini", ".properties",
    ".js", ".jsx", ".mjs", ".cjs", ".ts", ".tsx", ".yml", ".yaml", ".cs", ".java", ".swift", ".gradle", ".repl", ".resc",
    ".robot", ".resource",
)  # fmt: skip
# Docs define IDs rather than cite them; the rest is generated (the EEZ UI) or vendor and hardware files.
SKIPPED_FOLDERS = ("docs/", "src/display/ui/default/eez/", "pcb/", "eez-ui/")

MARKDOWN = MarkdownIt("commonmark").enable("table")


def tracked_files():
    listing = subprocess.run(["git", "ls-files", "-z"], check=True, stdout=subprocess.PIPE).stdout.decode("utf-8")
    return [path for path in listing.split("\0") if path]


def plain_text(inline):
    """The visible text of an inline token: `**L-180**` and `[SQ-05](...)` read as L-180 and SQ-05; a line break reads as a
    space, so a heading over two lines keeps its ID apart from its title."""
    parts = []
    for child in inline.children or []:
        if child.type in ("text", "code_inline"):
            parts.append(child.content)
        elif child.type in ("softbreak", "hardbreak"):
            parts.append(" ")
    return "".join(parts)


def definitions(text):
    """The IDs one Markdown document defines: headings that start with an ID, and table body rows whose first cell does."""
    found = set()
    tokens = MARKDOWN.parse(text)
    in_body = False
    first_cell = False
    for index, token in enumerate(tokens):
        if token.type == "tbody_open":
            in_body = True
        elif token.type == "tbody_close":
            in_body = False
        elif token.type == "tr_open":
            first_cell = in_body
        elif token.type in ("heading_open", "td_open") and index + 1 < len(tokens):
            if token.type == "td_open" and not first_cell:
                continue
            first_cell = False
            match = LEADING_ID.match(plain_text(tokens[index + 1]))
            if match:
                found.add(match.group(1))
    return found


def defined_ids(paths):
    defined = set()
    for path in paths:
        if not path.lower().endswith(".md"):
            continue
        try:
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                text = f.read()
        except OSError:
            continue  # a tracked link whose target is missing defines nothing, not even by its name
        name = SIDE_QUEST_FILE.search(path)
        if name:
            defined.add(name.group(1))
        entry = entry_id(path)
        if entry:
            defined.add(entry)
        defined |= definitions(text)
    return defined


def entry_folder(path):
    """The entry folder a file sits in directly, or None."""
    folder = under_entry_folder(path)
    if folder and "/" not in path[len(folder) :]:
        return folder
    return None


def under_entry_folder(path):
    """The entry folder a file sits anywhere below, or None."""
    for folder in ENTRY_FOLDERS:
        if path.startswith(folder):
            return folder
    return None


def entry_id(path):
    """The ID an entry file is named after when the name is one of its folder's kinds (`docs/fork/ledger/D-15.md`), else None."""
    folder = entry_folder(path)
    if not folder or not path.endswith(".md"):
        return None
    name = path[len(folder) : -len(".md")]
    if re.fullmatch(ID_PATTERN, name) and name.split("-")[0] in ENTRY_FOLDERS[folder]:
        return name
    return None


def first_heading(text):
    """The visible text of a document's first heading, or None."""
    tokens = MARKDOWN.parse(text)
    for index, token in enumerate(tokens):
        if token.type == "heading_open" and index + 1 < len(tokens):
            return plain_text(tokens[index + 1])
    return None


def layout_findings(paths):
    """(path, problem) for each file in a subfolder of an entry folder, each entry file that is misnamed or headed with
    another ID, and each entry that one of OLD_HOMES defines again."""
    entry_kinds = {kind for kinds in ENTRY_FOLDERS.values() for kind in kinds}
    for path in paths:
        below = under_entry_folder(path)
        if below and not entry_folder(path):
            # A subfolder would hide the file from the listings and their field check (scripts/docs/index.py).
            yield path, "move it into `%s` itself: entries are not kept in subfolders" % below
            continue
        folder = entry_folder(path)
        if folder and path[len(folder) :] != FOLDER_README:
            name = entry_id(path)
            if not name:
                kinds = ", ".join(ENTRY_FOLDERS[folder])
                yield path, "name it `<ID>.md`, with an ID of kind %s (new ones are `<kind>-T<card>-<n>`)" % kinds
                continue
            try:
                with open(path, "r", encoding="utf-8", errors="replace") as f:
                    heading = first_heading(f.read())
            except OSError:
                continue  # a tracked link whose target is missing; git shows it, and it defines nothing here
            match = LEADING_ID.match(heading or "")
            if not match or match.group(1) != name:
                yield path, "start its first heading with %s" % name
        elif path in OLD_HOMES:
            try:
                with open(path, "r", encoding="utf-8", errors="replace") as f:
                    again = sorted(i for i in definitions(f.read()) if i.split("-")[0] in entry_kinds)
            except OSError:
                continue
            if again:
                yield path, "defines %s; move each to `docs/fork/ledger/<ID>.md` or `docs/fork/tasks/<ID>.md`" % ", ".join(again)


def link_targets(text):
    """The destination of each link and image in a Markdown document, as it is written. Code and HTML are not parsed."""

    def walk(tokens):
        for token in tokens:
            if token.type == "link_open":
                yield token.attrGet("href")
            elif token.type == "image":
                yield token.attrGet("src")
            if token.children:
                yield from walk(token.children)

    return [target for target in walk(MARKDOWN.parse(text)) if target]


def broken_links(paths):
    """(path, target) for each relative link in the fork's Markdown files whose target is no tracked file or folder. A
    link to a web address or only to a heading is left alone, and so is the part of a target after `#` or `?`."""
    files = set(paths)
    folders = {"."}
    for path in paths:
        folder = posixpath.dirname(path)
        while folder:
            folders.add(folder)
            folder = posixpath.dirname(folder)
    for path in paths:
        if not path.endswith(".md") or not path.startswith(LINK_CHECKED):
            continue
        try:
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                text = f.read()
        except OSError:
            continue  # a tracked link whose target is missing; git shows it, and it links nowhere here
        for target in link_targets(text):
            name = unquote(re.split(r"[#?]", target, maxsplit=1)[0])
            if not name or URL_SCHEME.match(target):
                continue
            if name.startswith("/"):
                resolved = posixpath.normpath(name.lstrip("/"))  # GitHub reads a leading slash from the repository's root
            else:
                resolved = posixpath.normpath(posixpath.join(posixpath.dirname(path), name))
            if resolved not in files and resolved not in folders:
                yield path, target


def source_files(paths):
    for path in paths:
        if path.lower().endswith(SUFFIXES) and not path.startswith(SKIPPED_FOLDERS):
            yield path


def findings(path, defined):
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for number, line in enumerate(f, 1):
            if IGNORE_MARKER in line:
                continue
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

    layout = list(layout_findings(paths))
    report += ["", "## Ledger entries and cards out of place", ""]
    if not layout:
        report.append("None.")
    else:
        report.append("%d files. Each entry is `docs/fork/ledger/<ID>.md` or `docs/fork/tasks/<ID>.md`, headed with its ID." % len(layout))
        report += ["", "| file | fix |", "|---|---|"]
        for path, problem in layout:
            report.append("| `%s` | %s |" % (path, problem))
    broken = list(broken_links(paths))
    report += ["", "## Links to files that do not exist", ""]
    if not broken:
        report.append("None.")
    else:
        report.append("%d links in the fork's Markdown files point at nothing. Fix the path." % len(broken))
        report += ["", "| file | link |", "|---|---|"]
        for path, target in broken:
            report.append("| `%s` | `%s` |" % (path, target))
    text = "\n".join(report) + "\n"
    print(text, end="")
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write(text)

    if not found and not layout and not broken:
        return 0
    if os.environ.get("REPORT_ONLY") == "1":
        print("::warning title=doc-refs::%d lines name an ID the docs do not define, %d entry files are out of place, "
              "%d links point at nothing (report only)." % (total, len(layout), len(broken)))
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
