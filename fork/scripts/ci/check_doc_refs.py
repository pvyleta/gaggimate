#!/usr/bin/env python3
"""Finds IDs in source files that name nothing in the fork's docs, and links in the fork's docs that point at nothing.

The fork's IDs name what the docs record: the former ledger's facts (L-NNN), risks (R-NN) and decisions (D-NN), now
spread over the docs (fork/docs/id-map.md), and the former task cards (T-NN), side quests (SQ-NN) and questions (Q-NN),
now GitHub issues (fork/docs/ISSUES.md). Entries added late were numbered within their card (`L-T<card>-<n>`). A comment
may name such an ID as a pointer to the detail behind it (AGENTS.md hard rule 9, D-18). This check flags an ID that the
docs do not define: a typo, or a dead reference.

An ID counts as defined where a reader of the rendered docs sees it defined: a heading that starts with it
(`### L-180`) or the first cell of a table body row (`| T-57 | ... |`). The docs are read with markdown-it-py, a
CommonMark parser with tables (fork/scripts/ci/doc-refs-requirements.txt), so code blocks, HTML comments and HTML blocks
never define anything.

It also follows the relative links of the fork's own Markdown files (LINK_CHECKED) and flags one whose target is no
tracked file or folder, so that a link left behind when a doc moves (T-40) fails here, not when a reader clicks it.

A source line that holds something shaped like an ID but is not a reference (a literal, a part number) is skipped when it
also carries the marker `doc-refs: ignore`.

    python -m pip install --require-hashes -r fork/scripts/ci/doc-refs-requirements.txt
    python fork/scripts/ci/check_doc_refs.py            exit 1 if there are findings
    REPORT_ONLY=1 python fork/scripts/ci/check_doc_refs.py    report them, exit 0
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
# The Markdown files whose relative links are followed: the fork's own docs. Upstream's files are left out, so that a merge
# from upstream is never held up by a link of theirs.
LINK_CHECKED = ("fork/", "AGENTS.md", "CLAUDE.md")
URL_SCHEME = re.compile(r"^[A-Za-z][A-Za-z0-9+.-]*:")
IGNORE_MARKER = "doc-refs: ignore"
SUFFIXES = (
    ".c", ".cpp", ".h", ".hpp", ".s", ".ld", ".proto", ".options", ".py", ".sh", ".tcl", ".ini", ".properties",
    ".js", ".jsx", ".mjs", ".cjs", ".ts", ".tsx", ".yml", ".yaml", ".cs", ".java", ".swift", ".gradle", ".repl", ".resc",
    ".robot", ".resource",
)  # fmt: skip
# Docs define IDs rather than cite them; the rest is generated (the EEZ UI) or vendor and hardware files.
SKIPPED_FOLDERS = ("docs/", "fork/docs/", "src/display/ui/default/eez/", "pcb/", "eez-ui/")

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
        defined |= definitions(text)
    return defined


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

    if not found and not broken:
        return 0
    if os.environ.get("REPORT_ONLY") == "1":
        print("::warning title=doc-refs::%d lines name an ID the docs do not define, %d links point at nothing "
              "(report only)." % (total, len(broken)))
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
