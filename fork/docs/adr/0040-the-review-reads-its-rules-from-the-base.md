# 40. The review reads its rules from the base

- **Status:** Accepted
- **Date:** 2026-12-12
- **Decided by:** Owner

## Context

The required review takes its script and `rules.md` from the pull request's base commit, so that a pull request is
judged by the review already merged ([ADR 37](0037-the-claude-review-approves-changes-to-itself.md), which amends
[ADR 21](0021-a-claude-review-replaces-coderabbit-in.md)). The whole-fork review (#240) found two gaps next to that
(#313), both in workflows that hold the owner's Claude token:

1. **The review read the pull request's own `AGENTS.md`.** `claude-review.yml` checks out the head, and `task.md` sent
   Claude to `AGENTS.md`, "the repository's rules", in that checkout (VERIFIED, `claude_review.py` `task_text()` at
   `3f47e30`). `rules.md` says AGENTS.md's hard rules decide most reviews, and no STRICT path covers it, so a pull
   request that edits `AGENTS.md`, a docs-only one included, was judged by its edited rules. Claude Code in the runner
   may also load the head's `CLAUDE.md` and `.claude/settings.json`, with its hooks, while a token with
   `pull-requests: write` is in the job's environment: which setting sources the pinned `claude-code-action` loads is
   UNVERIFIED (its `action.yml` could not be read from the session that made this change).
2. **The comment workflow answered on a pull request from another repository.** `claude.yml` checks who wrote the
   comment, not where the pull request comes from. `issue_comment` runs in this repository's context with its secrets,
   and the action works on the pull request's branch, so the owner's comment on a stranger's pull request could hand
   that pull request's `CLAUDE.md`, `.claude/` settings and files to an agent holding `contents: write` and the owner's
   Claude token. How the pinned action checks out a pull request from another repository is UNVERIFIED.

The alternative to the first point was to keep the head's `AGENTS.md` and add it to the merge gate's STRICT paths. That
leaves the head's `CLAUDE.md` and `.claude/` in reach of the review, and a STRICT rule guards against mistakes more than
against intent (ADR 37).

## Decision

**The review reads its rules from the base.** `claude-review.yml` takes `AGENTS.md` and `CLAUDE.md` from the base commit
with the script and `rules.md`, and fails when the base lacks one. `claude_review.py` copies both next to `task.md`,
which names that copy as the repository's rules and says that the change's own `AGENTS.md` and `CLAUDE.md` are part of
the change under review. The copy of `CLAUDE.md` imports `AGENTS.md` by a path relative to itself, so the import
reaches the base's copy beside it. Before Claude starts, the workflow removes every `CLAUDE.md`, `CLAUDE.local.md`,
`.mcp.json` and `.claude/` folder from the checkout, and fails if one is left. Claude reads a change to them in the
diff, and each such file as the change leaves it under `.review/removed/`. The pinned action may have an input that
keeps project settings out more cleanly; it could not be checked, so the files are removed. `AGENTS.md` is not added to
the STRICT paths.

**The comment workflow stops on a pull request from another repository.** For a comment, a review or a review comment on
a pull request, `claude.yml` first reads the pull request with `gh api` and runs the action only when
`head.repo.full_name` is this repository. A deleted head repository counts as another one. Such a run ends green, with a
notice. Comments on issues work as before, and the check of the commenter's association stays.

This extends ADR 37.

## Consequences

- A pull request that changes `AGENTS.md` or `CLAUDE.md` is judged by the rules already merged, and its change is
  reviewed like any other: the same cost the owner accepted for the review's own files in ADR 37.
- The files `AGENTS.md` links to (the safety docs, the ADRs) are read as the change leaves them, as any other file; the
  rules' own text is the base's.
- The comment workflow does not answer on pull requests from forks. The owner reviews those by hand, or brings the
  change onto a branch of this repository first.
- The workflow file still comes from the pull request, the gap ADR 21 accepts: a pull request that edits
  `claude-review.yml` can undo all of this for its own review.
- That Claude Code then loads none of the head's settings, hooks or instructions is DERIVED from the files being gone;
  that the action itself needs none of them is UNVERIFIED until the first pull request runs through the new workflow.
