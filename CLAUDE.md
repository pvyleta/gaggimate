@AGENTS.md

The project's instructions are in AGENTS.md, imported above, so that every agent reads the same rules: change them
there. This file adds only what is specific to Claude Code in the owner's desktop app.

- Sessions start in a worktree under `.claude/worktrees/`, cut from the local `master`. The SessionStart hook in
  `.claude/settings.json` runs `fork/scripts/dev/sync_master.sh`, taken from the main checkout, which brings both up to
  `origin/master` and prepares the worktree. A hook blocks Edit and Write on the main checkout from inside a worktree.
- After opening a pull request, check it is bound to the session (`get_status`, else `bind_pr`) and turn Auto-fix on.
- In every message that reports on a pull request (opened, pushed, CI or review status, waiting for merge), end with one
  plain line on archiving, because nobody is told when a pull request merges: "Safe to archive once this merges",
  "Not yet: <what is still open>", or "Safe to archive now: nothing left to do here". Name which pull requests or
  unfinished work gate it.
- The main checkout's `.claude/settings.local.json` (not in git) turns off connectors and skills this project does not
  need; a missing tool is probably off there. A worktree session cannot edit it, so give the owner the change to make.
- Keep token use low: search the long docs instead of reading them whole, use subagents for wide searches and hard
  problems, and the most expensive model only for exceptionally hard ones.
- Run long builds (the first STM32 build, a full native run, the simulators) in the background.
