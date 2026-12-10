#!/usr/bin/env python3
"""Lists the fork's task cards and ledger entries, and checks the fields those lists need.

Each card is a file `fork/docs/tasks/<ID>.md` and each fact, risk, decision or question a file
`fork/docs/ledger/<ID>.md`, so that pull requests running side by side add files instead of rows at the same spot in one
table (D-T74-1); the listings of TASKS.md and LEDGER.md are printed from those files. An entry file starts with a
heading that names its ID (a card's heading adds its title), then fields as list items, `- **Status:** open`:

    card (T)        Status, Who, Depends on
    fact (L)        Section (a section of LEDGER.md, such as `6. The STM32 port`), Status
    risk (R)        Severity, Status
    decision (D)    Date, By, State
    question (Q)    none: a closed question is struck through, ~~like this~~

    python fork/scripts/docs/index.py tasks [--status open]       the queue, by ID
    python fork/scripts/docs/index.py ledger [--kind L] [--section 6]
    python fork/scripts/docs/index.py next-card                   the next free card number in this checkout
    python fork/scripts/docs/index.py check                       exit 1 if an entry lacks a field above, or a card's
                                                             Status starts with a word other than proposed, open,
                                                             in progress, done, deferred, shelved, skipped or moved

fork/scripts/ci/check_doc_refs.py checks the file names and headings; this script reads only what is inside.
"""

import argparse
import os
import re
import subprocess
import sys

TASKS = "fork/docs/tasks"
LEDGER = "fork/docs/ledger"
README = "README.md"
REQUIRED = {
    "T": ("Status", "Who", "Depends on"),
    "L": ("Section", "Status"),
    "R": ("Severity", "Status"),
    "D": ("Date", "By", "State"),
    "Q": (),
}
FIELD = re.compile(r"^- \*\*([^*:]+):\*\*(.*)$")
# A card's Status starts with one of these words; `tasks --status` filters on it (fork/docs/tasks/README.md).
STATUS_WORD = re.compile(r"^(?:proposed|open|in progress|done|deferred|shelved|skipped|moved)\b")
SECTION = re.compile(r"^#{2,3}\s+(\d+(?:\.\d+)*)\.?\s")
SECTION_NUMBER = re.compile(r"^(\d+(?:\.\d+)*)\.?(?:\s|$)")
SHORT = 100


class Entry:
    def __init__(self, path, ident, title, fields, text):
        self.path = path
        self.ident = ident
        self.title = title
        self.fields = fields
        self.text = text

    @property
    def kind(self):
        return self.ident.split("-")[0]


def parse(path, content):
    """An entry from its file. The ID is the file's name, which check_doc_refs.py holds to the first heading; the title is
    the rest of that heading. Then the first value of each `- **Name:**` field, and the first paragraph that is not a
    field, joined over its lines."""
    ident = os.path.basename(path)[: -len(".md")]
    title, fields, paragraph = None, {}, []
    done = False
    for line in content.splitlines():
        if title is None:
            if line.startswith("# "):
                words = line[2:].strip().split(None, 1)
                if words and words[0].strip("*_`") == ident:
                    words = words[1:]
                title = words[0].strip() if words else ""
            continue
        match = FIELD.match(line)
        if match:
            fields.setdefault(match.group(1).strip(), match.group(2).strip())
        elif paragraph and not done:
            if line.strip():
                paragraph.append(line.strip())
            else:
                done = True
        elif line.strip() and not paragraph and not line.startswith(("-", " ", "#")):
            paragraph.append(line.strip())
    return Entry(path, ident, title or "", fields, " ".join(paragraph))


def sort_key(ident):
    """Numbered IDs first (`L-185`), then those numbered within a card, by card and number."""
    parts = ident.split("-")
    if len(parts) == 3 and parts[1].startswith("T") and parts[1][1:].isdigit() and parts[2].isdigit():
        return (parts[0], 1, int(parts[1][1:]), int(parts[2]))
    if len(parts) == 2 and parts[1].isdigit():
        return (parts[0], 0, int(parts[1]), 0)
    return (parts[0], 2, 0, 0)


def read_entries(folder):
    entries = []
    if not os.path.isdir(folder):
        return entries
    for name in os.listdir(folder):
        if not name.endswith(".md") or name == README:
            continue
        path = os.path.join(folder, name).replace("\\", "/")
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            entries.append(parse(path, f.read()))
    entries.sort(key=lambda e: sort_key(e.ident))
    return entries


def ledger_sections(path="fork/docs/LEDGER.md"):
    """The section numbers LEDGER.md has headings for: `2.1`, `6`."""
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            return {m.group(1) for m in (SECTION.match(line) for line in f) if m}
    except OSError:
        return set()


def section_number(value):
    match = SECTION_NUMBER.match(value or "")
    return match.group(1) if match else None


def in_section(entry, wanted):
    number = section_number(entry.fields.get("Section"))
    return number is not None and (number == wanted or number.startswith(wanted + "."))


def shorten(text, full):
    text = text.replace("|", "\\|")
    if full or len(text) <= SHORT:
        return text
    return text[: SHORT - 3].rstrip() + "..."


def table(header, rows):
    lines = ["| " + " | ".join(header) + " |", "|" + "---|" * len(header)]
    lines += ["| " + " | ".join(row) + " |" for row in rows]
    return "\n".join(lines)


def list_tasks(entries, status=None, full=False):
    rows = []
    for e in entries:
        value = e.fields.get("Status", "")
        if status and not value.lower().startswith(status.lower()):
            continue
        rows.append([e.ident, shorten(e.title, full), e.fields.get("Who", ""), e.fields.get("Depends on", ""),
                     shorten(value, full)])
    return table(["ID", "Task", "Who", "Depends on", "Status"], rows)


def list_ledger(entries, kind=None, section=None, full=False):
    rows = []
    for e in entries:
        if kind and e.kind != kind:
            continue
        if section and not in_section(e, section):
            continue
        if e.kind == "L":
            about = "%s; %s" % (section_number(e.fields.get("Section")) or "?", e.fields.get("Status", ""))
        elif e.kind == "R":
            about = "%s; %s" % (e.fields.get("Severity", ""), e.fields.get("Status", ""))
        elif e.kind == "D":
            about = "; ".join(v for v in (e.fields.get("Date"), e.fields.get("State")) if v)
        else:
            about = "closed" if e.text.startswith("~~") else "open"
        rows.append([e.ident, shorten(about, full), shorten(e.text, full)])
    return table(["ID", "Section or state", "Text"], rows)


def next_card(entries):
    numbers = [sort_key(e.ident)[2] for e in entries if sort_key(e.ident)[1] == 0]
    return "T-%02d" % (max(numbers, default=0) + 1)


def problems(tasks, ledger, sections):
    """(path, problem) for each field a listing needs and an entry lacks, each card whose Status starts with another
    word, and each fact whose section LEDGER.md lacks."""
    for e in tasks + ledger:
        for name in REQUIRED.get(e.kind, ()):
            if not e.fields.get(name):
                yield e.path, "add the field `- **%s:** ...`" % name
        if e.kind == "T" and e.fields.get("Status") and not STATUS_WORD.match(e.fields["Status"]):
            yield e.path, "start Status with proposed, open, in progress, done, deferred, shelved, skipped or moved"
        if e.kind == "L" and e.fields.get("Section"):
            number = section_number(e.fields["Section"])
            if number not in sections:
                yield e.path, "Section `%s` is no section of LEDGER.md" % e.fields["Section"]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    tasks_cmd = sub.add_parser("tasks", help="the queue of cards")
    tasks_cmd.add_argument("--status", help="only cards whose status starts with this word, such as open or proposed")
    tasks_cmd.add_argument("--full", action="store_true", help="do not shorten long cells")
    ledger_cmd = sub.add_parser("ledger", help="facts, risks, decisions and questions")
    ledger_cmd.add_argument("--kind", choices=["L", "R", "D", "Q"])
    ledger_cmd.add_argument("--section", help="a LEDGER.md section number; 2 includes 2.1 to 2.5")
    ledger_cmd.add_argument("--full", action="store_true", help="do not shorten long cells")
    sub.add_parser("next-card", help="the next free card number in this checkout")
    sub.add_parser("check", help="exit 1 if an entry lacks a field the listings need")
    args = parser.parse_args(argv)

    root = subprocess.run(["git", "rev-parse", "--show-toplevel"], check=True, stdout=subprocess.PIPE, text=True)
    os.chdir(root.stdout.strip())

    if args.command == "tasks":
        print(list_tasks(read_entries(TASKS), args.status, args.full))
    elif args.command == "ledger":
        print(list_ledger(read_entries(LEDGER), args.kind, args.section, args.full))
    elif args.command == "next-card":
        print("%s (the highest card here plus one; an open pull request may hold it already)" % next_card(
            read_entries(TASKS)))
    else:
        found = list(problems(read_entries(TASKS), read_entries(LEDGER), ledger_sections()))
        for path, problem in found:
            print("%s: %s" % (path, problem))
        if found:
            return 1
        print("All cards and ledger entries have the fields the listings need.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
