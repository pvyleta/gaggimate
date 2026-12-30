#!/usr/bin/env bash
# Brings the local master, and a new session worktree, up to date with origin/master. master changes only on GitHub,
# through merged pull requests (AGENTS.md, Git workflow). The SessionStart hook in .claude/settings.json runs this when
# a Claude Code session starts; other agents run it themselves:
#
#   bash fork/scripts/dev/sync_master.sh
#
# It only fetches and fast-forwards, and only clean trees. In a session worktree it then runs
# fork/scripts/dev/prepare_checkout.py, which creates the generated files that the first firmware build would (T-66). It reports
# what it left alone and always exits 0, so it cannot stop a session from starting. It does nothing in CI.
set -u

if [[ -n "${CI:-}" || -n "${GITHUB_ACTIONS:-}" ]]; then exit 0; fi
export GIT_TERMINAL_PROMPT=0

say() { echo "sync_master: $*"; }

# Claude Code gives a hook its input as JSON on stdin. In a desktop-app worktree session the hook runs in the main
# checkout, so only the "cwd" field of that input names the session's worktree. Run by hand, the current folder counts.
dir=$PWD
if [[ ! -t 0 ]]; then
    input=$(timeout 5 cat 2>/dev/null) || input=""
    cwd=$(sed -n -E 's/.*"cwd"[[:space:]]*:[[:space:]]*"(([^"\\]|\\.)*)".*/\1/p' <<<"$input" | head -n 1)
    cwd=${cwd//\\\\/\/} # a Windows path arrives with its backslashes doubled
    if [[ -n "$cwd" && -d "$cwd" ]]; then dir=$cwd; fi
fi

top=$(git -C "$dir" rev-parse --show-toplevel 2>/dev/null) || exit 0
common=$(git -C "$top" rev-parse --path-format=absolute --git-common-dir 2>/dev/null) || exit 0
main=${common%/.git}

# Both sides of the refspec are named: a single-branch clone may not map master to origin/master by itself.
if ! timeout 30 git -C "$top" fetch --quiet --no-tags origin +refs/heads/master:refs/remotes/origin/master 2>/dev/null; then
    say "could not fetch origin/master (offline?), so master may be stale"
    exit 0
fi
git -C "$top" rev-parse --verify --quiet origin/master >/dev/null || exit 0

# The local master: never moved while it has commits of its own. In the main checkout it moves with a clean tree only.
ahead=$(git -C "$main" rev-list --count origin/master..master 2>/dev/null || echo 0)
if ((ahead > 0)); then
    say "WARNING: the local master has $ahead commit(s) that origin/master lacks. They have to go through a pull"
    say "request first: fork/docs/development/git-workflow.md, 'Shared checkouts'."
elif [[ "$(git -C "$main" symbolic-ref --quiet --short HEAD 2>/dev/null)" != master ]]; then
    # Another branch is checked out there, so move master alone. git refuses if a worktree has master checked out.
    git -C "$main" fetch --quiet . refs/remotes/origin/master:refs/heads/master 2>/dev/null ||
        say "could not move the local master"
elif [[ -n "$(git -C "$main" status --porcelain)" ]]; then
    say "the main checkout has uncommitted changes, so it was not updated"
else
    # --no-overwrite-ignore: an ignored file, such as personal settings, is never replaced by one master now tracks.
    git -C "$main" merge --quiet --ff-only --no-overwrite-ignore origin/master ||
        say "could not fast-forward the main checkout"
fi

# A session worktree is cut from the local master. Move it up too while it has no work of its own. Other worktrees (the
# shelved branches) are left alone.
shopt -s nocasematch # Windows paths: the drive letter's case varies between sources
in_session_worktree=false
if [[ "$top" == "$main"/.claude/worktrees/* ]]; then in_session_worktree=true; fi
shopt -u nocasematch
if $in_session_worktree; then
    if [[ -z "$(git -C "$top" status --porcelain)" ]] && git -C "$top" merge-base --is-ancestor HEAD origin/master; then
        git -C "$top" merge --quiet --ff-only --no-overwrite-ignore origin/master ||
            say "could not fast-forward this worktree"
    else
        behind=$(git -C "$top" rev-list --count HEAD..origin/master 2>/dev/null || echo 0)
        if ((behind > 0)); then
            say "this worktree has work of its own and lacks $behind commit(s) of origin/master"
        fi
    fi
    # A new worktree lacks the files that a first firmware build generates, and PlatformIO then wipes .pio/build at the
    # second build, which compiles everything again (T-66). Create them now, after the fast-forward. Missing files only.
    if [[ -f "$top/fork/scripts/dev/prepare_checkout.py" ]]; then
        py=$(command -v python python3 2>/dev/null | head -n 1)
        if [[ -z "$py" ]]; then
            say "no python found, so fork/scripts/dev/prepare_checkout.py was not run"
        else
            PYTHONUTF8=1 timeout 60 "$py" "$top/fork/scripts/dev/prepare_checkout.py" --quiet </dev/null ||
                say "fork/scripts/dev/prepare_checkout.py failed; run it before the first build"
        fi
    fi
fi
exit 0
