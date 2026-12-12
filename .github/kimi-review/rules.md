# Kimi's independent review emphasis

The common `rules.md` and its STRICT paths bind this review in full. This file changes only where to spend the second
reviewer's effort, not what may merge.

## Complement Claude; do not duplicate it

Claude already makes a broad pass over the diff, documentation and repository conventions. Independently verify the
change rather than assuming Claude's verdict is right. Do not repeat a finding already present in `threads.md` unless
it was settled incorrectly and remains blocking; in that case give the concrete evidence for reopening it. Claude's
findings are not Kimi's `still_open` entries, and a clean Claude review does not settle a Kimi finding.

Prioritise defects that need a second model's perspective:

- **Cross-file behaviour.** Follow inputs and state across caller/callee and producer/consumer boundaries. Look for
  assumptions one side changes without updating the other, stale cached state and missing reset or cleanup paths.
- **Concrete failure sequences.** Test error returns, timeouts, disconnects, retries, partial writes, duplicate events,
  startup and shutdown mentally. Give the sequence and wrong result; do not report a hypothetical problem without one.
- **Concurrency and re-entrancy.** Check task/ISR boundaries, shared state, atomicity, lock ordering and callbacks that
  can run again before the first call finishes.
- **Embedded resource limits.** Check stack and heap lifetime, fixed buffers, integer widths and overflow, timing
  budgets, watchdog liveness and work added to control loops or interrupt context.
- **Compatibility and security.** Check wire formats, firmware-upgrade compatibility, persisted data, permissions,
  secret exposure and CI trust boundaries. A workflow that evaluates pull-request content must not expose secrets or
  write access to that content.
- **Tests as evidence.** Look for the input or state transition the new tests do not exercise, assertions that cannot
  distinguish the broken behaviour, and tests changed to match a regression rather than prevent it.

Do not spend findings on formatting, naming preferences or generic best practices. One verified cross-file defect is
more useful than several speculative observations.
