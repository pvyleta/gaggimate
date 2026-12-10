# 18. Helpful IDs stay in code comments

- **Status:** Accepted
- **Date:** 2026-12-08
- **Decided by:** Owner
- **Was:** D-18 in the ledger (state: Decided)

## Decision

**Helpful IDs stay in comments (amends D-16's comment rule).** A comment explains why in its own words and may name the fork's IDs (`L-`, `T-`, `R-`, `D-`, `Q-`, `SQ-` and a number) as pointers to the detail in the docs. The owner wants the helpful ones kept, and tools must not remove them: the owner's answer that led to D-16 asked for no dead references, with the docs kept in the repo, not for no IDs. IDs also outlive the docs' move to `fork/docs/`, where paths do not. `doc-refs` (`fork/scripts/ci/check_doc_refs.py`) now flags only an ID that no doc defines, and blocks; on 2026-12-08 it found none. AGENTS.md hard rule 9, `.coderabbit.yaml`, SQ-06 decision 9 and T-41 say the same. The three `T-57` comments removed in PR 8 at CodeRabbit's request are back.
