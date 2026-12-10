@AGENTS.md

The project instructions are in AGENTS.md, imported above, so that every agent reads the same rules. Change them
there, not here. This file only adds notes specific to Claude Code.

## Claude Code notes

- Desktop-app sessions start in a worktree under `.claude/worktrees/`, cut from the local `master`. The SessionStart
  hook in `.claude/settings.json` runs `fork/scripts/dev/sync_master.sh`, which brings both up to `origin/master`. The desktop
  app takes that hook, and the script, from the main checkout, not from your worktree. A hook blocks Edit and Write on
  the main checkout from inside a worktree.
- Changes land through pull requests (AGENTS.md, Git workflow). In the desktop app, after opening one, check it is
  bound to the session (`get_status`, else `bind_pr`) and turn Auto-fix on.
- **Always say when the session can be archived.** You are not told when a pull request merges, and the owner cannot
  tell from the session whether it is safe to archive. So in every message that reports on a pull request (opened,
  pushed, CI or review status, waiting for merge), end with one plain line on archiving: "Safe to archive once this
  merges", "Not yet: <what is still open>", or "Safe to archive now: nothing left to do here". Say it every time, not
  only the first. If the session has several open pull requests or unfinished work, name which of them gate archiving.
- The main checkout's `.claude/settings.local.json` is excluded from git. It turns off connectors and skills that this
  project does not need. If a tool you expect is missing, it is probably turned off there. A worktree session cannot
  edit that file, so give the owner the change to make instead.
- Keep token use low. Search the long docs in `fork/docs/` (STM32-PORT.md, HANDOVER.md, PLAN.md) and the `fork/docs/ledger/`
  folder instead of reading them whole; `python fork/scripts/docs/index.py ledger` prints a one-line list, and
  `gh issue list -R pvyleta/gaggimate` the open issues. Use
  subagents for wide searches or for problems that are hard. Use the most expensive model only for problems that are
  exceptionally hard, and use it sparingly.
- Run long builds, such as the first STM32 build or a full native test run, in the background.
