# 18. Helpful IDs stay in code comments

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-18 in the ledger

## Context

[ADR 16](0016-the-fork-code-at-upstream-bar.md) said that comments cite the docs by path, never by a bare ID, and
CodeRabbit had asked for three `T-57` comments to go. The owner's answer that led to ADR 16 asked for no dead
references, with the docs kept in the repository. It did not ask for no IDs. IDs also outlive the docs' move to
`fork/docs/`, where paths do not. This amends ADR 16's comment rule.

## Decision

**Helpful IDs stay in comments.** A comment explains why in its own words, and may name the fork's IDs (`L-`, `T-`,
`R-`, `D-`, `Q-`, `SQ-` and a number) as pointers to the detail in the docs. The owner wants the helpful ones kept, and
tools must not remove them. `doc-refs` (`fork/scripts/ci/check_doc_refs.py`) flags only an ID that no doc defines, and
it blocks; on 2026-12-08 it found none. AGENTS.md hard rule 9, `.coderabbit.yaml`, SQ-06 decision 9 and T-41 say the
same.

## Consequences

The three `T-57` comments that were removed in pull request 8 at CodeRabbit's request are back. Since
[ADR 29](0029-docs-with-standard-names.md) the `L-`, `R-` and `D-` IDs resolve through [id-map.md](../id-map.md), and the
`T-`, `SQ-` and `Q-` ones through [ISSUES.md](../ISSUES.md).
