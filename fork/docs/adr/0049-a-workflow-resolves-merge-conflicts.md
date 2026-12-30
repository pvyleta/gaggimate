# 49. A workflow resolves pull requests' merge conflicts, or flags them

- **Status:** Accepted
- **Date:** 2026-12-19
- **Decided by:** Owner (2026-12-19)

## Context

GitHub sends no event when a push to a base branch makes an open pull request conflict. The agent that owns the pull
request never hears of it, and auto-merge waits. Stacked pull requests, whose base is another pull request's branch,
hit this each time the one below changes or merges. Merging the base in is usually mechanical, and the owner did not
want an expensive agent session spent on it.

## Decision

**`.github/workflows/fork-pr-conflicts.yml` resolves conflicts with Claude Sonnet, and hands over what it cannot.** It
runs after every push, and `fork/scripts/ci/pr_conflicts.sh` asks GitHub which open pull requests into or from the
pushed branch do not merge. It has no pull request trigger, because the resolve job runs Claude on a pull request's code
with secrets. For a newly conflicted pull request from this repository by the owner, the workflow merges the
base in and Claude (Sonnet, the owner's `CLAUDE_CODE_OAUTH_TOKEN`, git and file tools only, no settings or hooks from
the checkout) resolves the conflicted files. It commits and pushes only when confident, through the Claude GitHub App's
token, so CI and the Claude review run on the merge commit as on any push, and comments with what it did. When it is
not confident or the job fails, and for any other pull request, the pull request gets the label `conflict` and a
comment, which reaches the agent or person who owns it. A labelled pull request is not tried again; the label comes
off once the pull request merges cleanly.

## Consequences

A bad resolution can reach a pull request's branch; the Claude review and CI judge it like any push, so it cannot
merge past the gate. The App hands out its token only for a workflow file that matches `master`'s, so the resolve job
works only once this is on `master`; until the App's token works, every conflict ends in the label and comment.
Each resolution costs the owner's Claude usage.

## Amendment, 2026-12-24: safety files are left to a person (#437)

Whether a conflict was in safety code was left to Claude's judgement, and with auto-merge on, a resolution there could
reach `master` with no person having seen it. Now:

- **A person resolves a conflict in a safety or merge-gate file.** Before Claude runs,
  `fork/scripts/ci/conflict_guard.py` tests the conflicted files against the review's STRICT paths
  (`.github/claude-review/rules.md`) and the paths of the code that switches the heater, pump or valve (`MACHINE_PATHS`
  in the script itself since [ADR 57](0057-agents-install-firmware-without-asking.md)). One match hands the whole merge
  over, with the label and a comment that names the matching files. The script and both lists come from the default
  branch, so a pull request cannot loosen them.
- **Claude may push only to the pull request's own branch.** Its other git commands are fixed too, except the arguments
  of `git add` and `git rm`, and it may edit only files of the checkout outside `.git`, whose config could make git run
  another program. The workflow writes the history of the conflicted files to a file for it.
- **Claude may change only the files that conflicted.** A pre-push hook compares its merge commit with git's own merge
  of the two sides and refuses the push when any other file differs.
- **The comment after a resolution names the files that had conflicts.**
- **A run started by hand with a pull request's number tries it again even with the label.** A run whose Claude step
  gave no answer says so in its comment and links the run.

A safety file that merges without a conflict does not stop the resolver: it reaches the branch as git merged it.
