#!/usr/bin/env python3
"""Decides whether fork-pr-conflicts.yml may let Claude resolve a merge's conflicts, or leaves them to a person (ADR 49).

    python3 conflict_guard.py --branch <the pull request's branch>
    python3 conflict_guard.py --check-push <the pull request's commit> <the base's commit>

--branch: run it in the checkout with the conflicted merge. A person resolves a conflict in any file on the review's
STRICT paths (.github/claude-review/rules.md) or on the paths whose change makes an install wait for the owner
(install_needs_owner.py). Both lists are read from the copies beside this script, not from the checkout: the workflow
takes them from the default branch, so a pull request cannot shorten its own list.

Writes to GITHUB_OUTPUT (or prints):
  verdict  "resolve", "flag", or empty when the merge has no conflicts
  files    the conflicted files as a Markdown list
  reason   for "flag": why, as Markdown for the pull request's comment
  branch   for "resolve": the branch, which is then safe to put into Claude's list of allowed commands

--check-push: the pre-push hook of the same checkout. It refuses, with exit code 1, a push of anything but one merge of
the two commits that differs from git's own merge of them only in the files that conflicted.
"""

from __future__ import annotations

import argparse
import fnmatch
import json
import os
import re
import secrets
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "dev")]

import claude_review  # noqa: E402
import install_needs_owner  # noqa: E402

LIST_LIMIT = 50  # names in a comment
# The branch's name becomes part of a permission rule in the action's arguments, where a quote, a bracket, a comma or a
# wildcard would change what Claude may run. Git allows all but the wildcard in a name.
BRANCH_RE = re.compile(r"[A-Za-z0-9_][A-Za-z0-9._/-]*")


def conflicted_files() -> list[str]:
    out = subprocess.run(["git", "diff", "--name-only", "--diff-filter=U", "-z"], stdout=subprocess.PIPE, check=True)
    return sorted({os.fsdecode(name) for name in out.stdout.split(b"\0") if name})


def on_install_gate(path: str) -> bool:
    """Whether a git pathspec of install_needs_owner.PATHS covers the path: the file, its folder or a wildcard, where
    git's * also crosses folders, as fnmatch's does."""
    return any(
        path == spec or path.startswith(spec + "/") or fnmatch.fnmatchcase(path, spec)
        for spec in install_needs_owner.PATHS
    )


def for_a_person(files: list[str], rules: claude_review.Rules) -> list[str]:
    return [f for f in files if rules.strict_areas([f]) or on_install_gate(f)]


def markdown_list(files: list[str]) -> str:
    """One code span per name. A pull request chooses its file names, so none may break out of its span or line."""
    lines = []
    for name in files[:LIST_LIMIT]:
        shown = name if name.isprintable() else json.dumps(name)
        lines.append("- `" + shown.replace("`", "'") + "`")
    if len(files) > LIST_LIMIT:
        lines.append(f"- and {len(files) - LIST_LIMIT} more")
    return "\n".join(lines)


def decide(files: list[str], branch: str, rules: claude_review.Rules) -> dict[str, str]:
    result = {"verdict": "", "files": markdown_list(files), "reason": "", "branch": ""}
    if not files:
        return result
    held = for_a_person(files, rules)
    if held:
        reason = "A person must resolve these files, because they are on a safety or merge-gate path:\n\n"
        return result | {"verdict": "flag", "reason": reason + markdown_list(held)}
    if not BRANCH_RE.fullmatch(branch):
        reason = "The branch's name has characters that the resolver does not accept."
        return result | {"verdict": "flag", "reason": reason}
    return result | {"verdict": "resolve", "branch": branch}


def beyond_the_conflicts(commit: str, ours: str, theirs: str) -> list[str]:
    """The files that differ between the commit and git's own merge of ours and theirs, without the conflicted ones."""
    # merge-tree exits with 1 when the merge has conflicts; its tree then holds those files with conflict markers.
    merge = subprocess.run(["git", "merge-tree", "--write-tree", "--name-only", "--no-messages", "-z", ours, theirs],
                           stdout=subprocess.PIPE)
    if merge.returncode not in (0, 1):
        merge.check_returncode()
    tree, *conflicted = [os.fsdecode(part) for part in merge.stdout.split(b"\0") if part]
    diff = subprocess.run(["git", "diff-tree", "-r", "--no-renames", "--name-only", "-z", tree, commit],
                          stdout=subprocess.PIPE, check=True)
    changed = {os.fsdecode(name) for name in diff.stdout.split(b"\0") if name}
    return sorted(changed - set(conflicted))


def check_push(refs: str, ours: str, theirs: str) -> str:
    """Why the push may not leave, or an empty text. refs is what git gives a pre-push hook on stdin: a line
    "<local ref> <local commit> <remote ref> <remote commit>" for each pushed ref."""
    lines = refs.splitlines()
    if len(lines) != 1:
        return "it updates more or less than one branch."
    commit = lines[0].split()[1]
    parents = subprocess.run(["git", "rev-parse", "--verify", "--quiet", f"{commit}^@"], stdout=subprocess.PIPE,
                             text=True).stdout.split()
    if parents != [ours, theirs]:
        return "it is not a single merge of the base into the branch."
    if extra := beyond_the_conflicts(commit, ours, theirs):
        return "it changes files that did not conflict:\n" + markdown_list(extra)
    return ""


def write_output(values: dict[str, str]) -> None:
    # A random delimiter: a file named like a fixed one could end its value early and set the outputs after it.
    end = secrets.token_hex(16)
    text = "".join(f"{key}<<{end}\n{value}\n{end}\n" for key, value in values.items())
    if path := os.environ.get("GITHUB_OUTPUT"):
        with open(path, "a", encoding="utf-8") as f:
            f.write(text)
    print(json.dumps(values, indent=2))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Decide who resolves the conflicts of the merge in this checkout.")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--branch")
    mode.add_argument("--check-push", nargs=2, metavar=("OURS", "THEIRS"))
    args = parser.parse_args(argv)
    if args.check_push:
        if problem := check_push(sys.stdin.read(), *args.check_push):
            print(f"Push refused: {problem}", file=sys.stderr)
            return 1
        return 0
    rules = claude_review.parse_rules(claude_review.RULES.read_text(encoding="utf-8"))
    write_output(decide(conflicted_files(), args.branch, rules))
    return 0


if __name__ == "__main__":
    sys.exit(main())
