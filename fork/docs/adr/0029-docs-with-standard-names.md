# 29. Docs with standard names; the ledger split up

- **Status:** Accepted
- **Date:** 2026-12-10
- **Decided by:** Owner

## Context

The fork's knowledge sat in a ledger of numbered facts, risks, decisions and questions, a long HANDOVER.md rewritten by
every session, PLAN.md and STM32-PORT.md, which mixed design, measurements and history. Code comments pointed into them
by ID. This replaces the ledger part of [ADR 22](0022-one-file-per-ledger-entry-and.md), which had put each ledger entry
in a file of its own.

## Decision

The docs follow common practice: decisions as architecture decision records ([adr/](README.md)), how things work in
`architecture/`, the hardware in `hardware/`, safety in `safety/` (a simplified hazard log), procedures in `runbooks/`,
the development set-up in `development/`, and dated findings, measurements and dead ends in a lab notebook
(`lab-notebook/`), which is the fork's own record rather than documentation for upstream. `fork/docs/README.md` says
where things stand. [id-map.md](../id-map.md) resolves the old L-, R- and D- IDs. The split was mechanical (#207); the
wording is cleaned up afterwards (#209).

## Consequences

No new ledger entries: a finding goes in the issue's closing comment and, if it lasts, in the doc of its topic or the lab
notebook; a decision becomes an ADR.
