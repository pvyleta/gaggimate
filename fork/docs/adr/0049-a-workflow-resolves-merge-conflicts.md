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
