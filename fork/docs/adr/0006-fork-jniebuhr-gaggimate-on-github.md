# 6. Fork jniebuhr/gaggimate on GitHub

- **Status:** Accepted; amended by [ADR 28](0028-the-fork-own-files-live-under-fork.md)
- **Date:** 2026-12-05
- **Decided by:** Owner (asked), Assistant (did)
- **Was:** D-06 in the ledger

## Context

The port changes a few of upstream's own files and adds many of its own, so it needs a copy of upstream's repository
that can keep following upstream. The research notes (ledger, plan and handover) needed a home too. A full-history clone
of `jniebuhr/gaggimate` is about 955 MB (GitHub API `size` of 978,447 KB) and was too slow here, while the current tree
is about 19 MB.

## Decision

The work lives in a fork of `jniebuhr/gaggimate` under the owner's GitHub account. The fork is public. The clone is
shallow, and the `upstream` remote is kept. The docs sit at the repository root.

## Consequences

The first working branch was `gaggiuino-v3-port`, then `stm32-blackpill-spike`, and since 2026-12-07 it is `master`
([ADR 13](0013-the-work-lives-on-the-fork.md)). Because the fork is public, nothing private may be committed (AGENTS.md,
hard rule 4). The docs no longer sit at the root: [ADR 28](0028-the-fork-own-files-live-under-fork.md) moved the fork's
own files under `fork/`.
