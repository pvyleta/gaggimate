#!/usr/bin/env bash
# Brings the local master, and a new session worktree, up to date with origin/master. master changes only on GitHub,
# through merged pull requests (AGENTS.md, Git workflow). The SessionStart hook in .claude/settings.json runs this when
# a Claude Code session starts; other agents run it themselves:
#
#   bash scripts/sync_master.sh
#
# It only fetches and fast-forwards, and only clean trees. It reports what it left alone and always exits 0, so it
# cannot stop a session from starting. It does nothing in CI.
set -u

if [[ -n "${CI:-}" || -n "${GITHUB_ACTIONS:-}" ]]; then exit 0; fi
export GIT_TERMINAL_PROMPT=0

say() { echo "sync_master: $*"; }

top=$(git rev-parse --show-toplevel 2>/dev/null) || exit 0
common=$(git -C "$top" rev-parse --path-format=absolute --git-common-dir 2>/dev/null) || exit 0
main=${common%/.git}

if ! timeout 30 git -C "$top" fetch --quiet --no-tags origin master 2>/dev/null; then
    say "could not fetch origin/master (offline?), so master may be stale"
    exit 0
fi
git -C "$top" rev-parse --verify --quiet origin/master >/dev/null || exit 0

# The main checkout: only while it is on master, has nothing of its own and is clean.
if [[ "$(git -C "$main" symbolic-ref --quiet --short HEAD 2>/dev/null)" == master ]]; then
    ahead=$(git -C "$main" rev-list --count origin/master..master 2>/dev/null || echo 0)
    if ((ahead > 0)); then
        say "WARNING: the local master has $ahead commit(s) that origin/master lacks. They have to go through a pull"
        say "request first: AGENTS.md, Git workflow, 'A commit on the local master'."
    elif [[ -n "$(git -C "$main" status --porcelain)" ]]; then
        say "the main checkout has uncommitted changes, so it was not updated"
    else
        git -C "$main" merge --quiet --ff-only origin/master || say "could not fast-forward the main checkout"
    fi
fi

# A session worktree is cut from the local master. Move it up too while it has no work of its own. Other worktrees (the
# shelved branches) are left alone.
if [[ "$top" == "$main"/.claude/worktrees/* ]]; then
    if [[ -z "$(git -C "$top" status --porcelain)" ]] && git -C "$top" merge-base --is-ancestor HEAD origin/master; then
        git -C "$top" merge --quiet --ff-only origin/master || say "could not fast-forward this worktree"
    else
        behind=$(git -C "$top" rev-list --count HEAD..origin/master 2>/dev/null || echo 0)
        if ((behind > 0)); then
            say "this worktree has work of its own and lacks $behind commit(s) of origin/master"
        fi
    fi
fi
exit 0
