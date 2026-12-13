# 45. Kimi is an independent second review gate

- **Status:** Withdrawn 2026-12-13: the owner's Kimi subscription ended, so the Kimi review was removed (#360) before
  it became a required check. ADR 21's single Claude review stands.
- **Date:** 2026-12-13
- **Decided by:** Owner

## Context

ADR 21 made Claude the only AI reviewer and its approval the pull-request approval. The owner wants a second model to
catch defects Claude misses, not another copy of the same review. One shared verdict or shared earlier-finding markers
would let one model settle the other's objection. A third-party GitHub Action would add another supply-chain and token
boundary; Kimi Code's documented CLI, non-interactive output and read-only custom agents are enough without one.

## Decision

**Kimi Code is an independent, required pull-request check beside Claude.** Claude keeps the broad repository review
and supplies the one approval the ruleset requires. Kimi independently emphasises cross-file behaviour, concrete
failure sequences, concurrency, embedded resource limits, compatibility, test evidence and CI trust boundaries. Both
read the common STRICT rules.

The official `@moonshot-ai/kimi-code` CLI runs with a Kimi Code Console membership API key and a base-commit custom agent limited to
`Read`, `Grep` and `Glob`. It has no shell, editing, network, delegation or GitHub tool. The workflow validates the
CLI's `stream-json` answer against the common answer schema before posting it with the workflow token. Kimi always
posts a `COMMENT` review and fails `kimi-review` on a blocking finding: only Claude changes the shared bot's approval
state. Malformed or missing output also fails the check.

Kimi and Claude use separate review and finding markers, earlier-round state and check names. The merge gate requires
both `claude-review` and `kimi-review`; neither model's reply can settle the other's finding. Review scripts, agents
and rules come from the base commit. The bootstrap pull request's own run stops because its base has no Kimi script,
and Kimi becomes required only after that pull request merges.

## Consequences

Every pull request consumes the owner's Kimi membership quota as well as the Claude subscription usage. The owner must
create and maintain `KIMI_API_KEY` in the Kimi Code Console; the existing OAuth sign-in is not the CI credential, and a
Kimi Open Platform key uses a different endpoint and billing system. Two models can disagree, and
both can produce false positives: the author answers the concrete finding, while the owner settles a disagreement that
cannot be resolved from code and evidence. Two reviews increase review latency and can create duplicate comments;
Kimi's instructions tell it not to repeat an existing finding without new evidence that it was settled incorrectly.

The CLI and its transitive dependencies are integrity-locked under `.github/kimi-review/npm/` and upgraded deliberately. Adding the required check after the bootstrap
merge means older pull requests need a branch update containing the Kimi workflow before they can pass the new gate.
