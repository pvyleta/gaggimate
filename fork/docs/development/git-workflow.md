# Git workflow

The full procedure behind AGENTS.md's Git workflow. `master` on the fork is the working branch ([ADR 13](../adr/0013-the-work-lives-on-the-fork.md)),
and it changes only through pull requests ([ADR 15](../adr/0015-changes-land-through-pull-requests.md)).

## The merge gate

A ruleset on `master` requires a pull request, the checks `ci-gate`, `claude-review`, `coderabbit`, `SonarCloud Code
Analysis` and `CodeQL`, one approving review and every conversation resolved, and it refuses force pushes and deletion. The approval
is the Claude review's, posted by `github-actions[bot]` ([ADR 21](../adr/0021-a-claude-review-replaces-coderabbit-in.md)):
agents open pull requests from the owner's account, and nobody can approve their own. CodeRabbit reviews too, asked by
`fork-coderabbit.yml` on every push; its threads must be resolved, its approval is not needed
([ADR 51](../adr/0051-coderabbit-reviews-every-pull-request.md)), and the required check `coderabbit` waits while its review
runs, if it starts within 150 s and for at most 40 minutes ([ADR 52](../adr/0052-the-gate-waits-for-a-running-coderabbit-review.md)). The local `master` only ever
fast-forwards to `origin/master`.

## At the start of a session

`bash fork/scripts/dev/sync_master.sh` fast-forwards the main checkout and a new session worktree to `origin/master`,
warns about commits that exist only on the local `master`, and in a new session worktree runs
`fork/scripts/dev/prepare_checkout.py`. Claude Code runs it through a SessionStart hook.

## Issue status

The status is GitHub's own, the coloured button under the issue's title. It is not a label.

| Status | When |
|---|---|
| Backlog | Not scheduled; every `priority: P3` issue nobody works on |
| Todo | P1 or P2, not started |
| In progress | Someone works on it, or it is merged and a check on the machine is left |
| In review | Its pull request is open |
| Done, Not planned, Duplicate | Closed |

Set it with `gh api -X PATCH repos/pvyleta/gaggimate/issues/<n> -f status="In progress"` and read it with
`gh api repos/pvyleta/gaggimate/issues/<n> --jq .status.name`. GitHub sets it by itself when the issue is closed.

## A change, step by step

Docs go this way too.

1. **Branch** from `origin/master`: `<issue>-short-name` (such as `142-pump-gate`), or `fix/...` and `docs/...` for work
   without an issue. Set the issue's status to In progress ([Issue status](#issue-status)).
2. **Commit** with a conventional message: `feat(stm32): ...`, `fix(controller): ...`, `docs: ...`. Format C/C++ first
   (AGENTS.md hard rule 8).
3. **Push and open the pull request**: `git push -u origin <branch>`, then
   `gh pr create -R pvyleta/gaggimate --base master --title "..." --body-file <file>`. The body follows
   `.github/pull_request_template.md` and names its issue with `Closes #NN`, or `Part of #NN` when the issue stays open.
   The title becomes the squash commit's message. One issue is one pull request. Set the issue's status
   to In review.
4. **Turn auto-merge on**: `gh pr merge <number> -R pvyleta/gaggimate --auto --squash`. GitHub merges once everything is
   green. Never merge past the gate (`gh pr merge --admin`, or the owner's bypass): that is the owner's. A pull request
   that cannot read the repository's secrets (from Dependabot or another fork) gets no SonarQube Cloud result and stays
   blocked on purpose; the owner decides about it.
5. **Answer the reviews.** Fix or answer every review comment and every failed check, then resolve the thread. So that
   review rounds end: from the second round on, push a fix only for correctness, safety, a broken check or a real gap in
   what the issue asks for, and put a round's fixes into one push. Answer other points (wording, style) in
   their thread with a one-line reason and resolve it without pushing; do not reopen what is resolved. Read the review's
   text too: points outside the changed lines have no thread, and the review may approve while they stand.
   - The Claude review runs on every push to a pull request that is not a draft, and approves once no finding is
     blocking; minor findings only open threads, and nits are folded into the review's text and need no answer.
   - If you answer a blocking finding instead of fixing it (it is wrong, or the owner decided otherwise), reply in its
     thread, then re-run the review on the same commit with the command at the end of its text
     (`gh run rerun <run id> -R pvyleta/gaggimate`, the latest run only); it reads your reply. Each run costs the
     owner's Claude usage, so re-run only for that or for a run that failed.
   - If a suggestion would weaken a safety path, decline it in the thread with the reason.
   - When a push to the base makes the pull request conflict, `fork-pr-conflicts.yml` merges the base in with Claude
     and comments; look at what it changed. If it could not, or a conflict is in a safety or merge-gate file, the pull
     request gets the `conflict` label and a comment: merge the base in yourself, resolve and push
     ([ADR 49](../adr/0049-a-workflow-resolves-merge-conflicts.md)). If the comment says that the resolver could not
     run, you can instead start the workflow by hand with the pull request's number.
   - Never write `@claude` in a comment: from the owner's account it would start the Claude Action, which is disabled
     but may be enabled again.
6. **After the merge**, bring the local `master` up: `git -C <main checkout> fetch origin`, then, if the main checkout is
   on `master` and clean, `git -C <main checkout> merge --ff-only --no-overwrite-ignore origin/master`. If it is on
   another branch, leave it there (another session may be using it): `git -C <main checkout> fetch origin master:master`
   moves `master` alone. If git refuses because an ignored file is in the way, tell the owner. GitHub deletes the merged
   branch, and a squash merge makes a new commit, so cut the next branch from `origin/master`.

A branch the owner said to keep separate, such as `sq-01-steam-refill`, is pushed without a pull request.

## Upstream merges

Take upstream's changes by [upstream-merge.md](../runbooks/upstream-merge.md): `git fetch upstream` and
`git merge upstream/master` on a branch. Its pull request lands as a merge commit (`--auto --merge`, never `--squash`),
because a squash would drop upstream's history from `master`
([ADR 20](../adr/0020-merge-commits-allowed-for-upstream-merges.md)). Never use GitHub's "Sync fork" button, and never
rebase `master`. The runbook's test of the frozen link comes before anything is flashed.

## Shared checkouts

- Other sessions may be working in the main checkout. Stage only your own hunks, and never use a bare `git stash`.
- The clone is shallow, and a full-history fetch is about 955 MB. Do not unshallow it.
- If the local `master` has commits that `origin/master` lacks (`sync_master.sh` warns), put them on a branch
  (`git -C <main checkout> branch <name> master`), push it and open its pull request. Then move the local `master` back,
  but only once the remote branch holds the same commit. This clone fetches only `master`, so fetch the branch by name
  and compare first; with the main checkout on `master` and clean:

  ```bash
  git -C <main checkout> fetch origin +refs/heads/<name>:refs/remotes/origin/<name> &&
      test "$(git -C <main checkout> rev-parse master)" = "$(git -C <main checkout> rev-parse origin/<name>)" &&
      git -C <main checkout> checkout --no-overwrite-ignore -B master origin/master
  ```

  If the main checkout is on another branch, leave that branch checked out (another session may be using it) and
  end the same chain with `git -C <main checkout> branch -f master origin/master` instead. Never use
  `git reset --hard` for it: that replaces ignored files. A commit that left `master` by mistake is still listed by
  `git -C <main checkout> reflog master`.
