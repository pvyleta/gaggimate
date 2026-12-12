# 41. The review reads its rules from the base

- **Status:** Accepted
- **Date:** 2026-12-12
- **Decided by:** Owner

## Context

The required review takes its script and `rules.md` from the pull request's base commit, so that a pull request is
judged by the review already merged ([ADR 37](0037-the-claude-review-approves-changes-to-itself.md), which amends
[ADR 21](0021-a-claude-review-replaces-coderabbit-in.md)). The whole-fork review (#240) found two gaps next to that
(#313), both in workflows that hold the owner's Claude token:

1. **The review's rules and settings hung on the pinned action alone.** `claude-review.yml` checks out the head, and
   `task.md` sent Claude to `AGENTS.md`, "the repository's rules", in that checkout (VERIFIED, `claude_review.py`
   `task_text()` at `3f47e30`). `rules.md` says AGENTS.md's hard rules decide most reviews, and no STRICT path covers
   it. What kept a pull request from being judged by its own edited rules was a step inside the pinned
   `claude-code-action` (`d305b0f`) that nothing in this repository named: on a pull request it deletes `.claude`,
   `.mcp.json`, `.claude.json`, `.gitmodules`, `.ripgreprc`, `CLAUDE.md`, `CLAUDE.local.md`, `AGENTS.md` and `.husky`
   at the repository's root, checks them out again from the tip of the base branch, and keeps the pull request's
   copies under `.claude-pr/` (VERIFIED 2026-12-12: the log of the review run on pull request 331 prints "Restoring
   ... from origin/master (PR head is untrusted)", and the action's `restore-config.ts` at that commit does it). That
   step leaves two things open. A `CLAUDE.md` in a subfolder stays the pull request's, and Claude Code reads it as
   instructions when it works in that folder. And the settings it restores, the base's `.claude/settings.json`, have
   a `SessionStart` hook that runs `fork/scripts/dev/sync_master.sh` from the checkout, which is the pull request's
   copy of that script, in a job that holds the owner's Claude token and a token with `pull-requests: write`. The
   action's own source warns that a restored hook runs whatever script the pull request provides. The script on
   `master` exits at once in CI; a pull request's need not.
2. **The comment workflow answered on a pull request from another repository.** `claude.yml` checks who wrote the
   comment, not where the pull request comes from. `issue_comment` runs in this repository's context with its secrets,
   and the action works on the pull request's branch, so the owner's comment on a stranger's pull request could hand
   that pull request's files to an agent holding `contents: write` and the owner's Claude token. The action's restore
   (point 1) swaps the root's Claude Code files there too, but every other file, the scripts the base's hook and the
   agent run included, stays the stranger's.

Two alternatives to the first point were dropped. Adding `AGENTS.md` to the merge gate's STRICT paths guards against
mistakes more than against intent (ADR 37) and does nothing about settings and hooks. Removing every `CLAUDE.md`,
`.mcp.json` and `.claude/` folder from the checkout in a workflow step was built first and failed in its own review:
the action's restore runs after it and puts the base's root files back, so the step's claim that the checkout holds
none was false, and the base's hook stayed.

## Decision

**The review reads its rules from the base.** `claude-review.yml` takes `AGENTS.md` and `CLAUDE.md` from the base commit
with the script and `rules.md`, and fails when the base lacks one. `claude_review.py` copies both next to `task.md`,
which names that copy as the repository's rules and says that the change's own `AGENTS.md` and `CLAUDE.md` are part of
the change under review. The copy of `CLAUDE.md` imports `AGENTS.md` by a path relative to itself, so the import
reaches the base's copy beside it. This holds whatever the action does to the checkout.

**The review loads no settings, hooks or `CLAUDE.md` from the checkout.** The workflow passes `--setting-sources user`
in `claude_args`, so Claude Code loads only the user settings that the action writes on the runner. `task.md` tells
Claude that the root's Claude Code files are the base branch's, that the change's own copies are under `.claude-pr/`,
and that a `CLAUDE.md` in a subfolder is a file under review. The action's restore stays as it is: it is the pinned
action's, and it is what keeps a `.mcp.json` of the change away. `AGENTS.md` is not added to the STRICT paths.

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
- With `--setting-sources user` Claude Code no longer loads the base's `CLAUDE.md` by itself either: the review has the
  repository's rules because `task.md` sends it to the copy of `AGENTS.md`, not because they are in its context from
  the start.
- That the action hands `--setting-sources` to Claude Code is VERIFIED in its source at the pinned commit
  (`base-action/src/parse-sdk-options.ts`: the flag replaces the default `user, project, local`). That Claude Code
  then loads no project settings, hooks or `CLAUDE.md`, a subfolder's included, is DERIVED from Claude Code's
  documentation of the setting sources, not seen in a run. A new pin of the action needs both checked again, and the
  restore's log line with them.
