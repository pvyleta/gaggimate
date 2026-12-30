# 57. Agents install firmware without asking, and electrical safety at the machine is the owner's

- **Status:** Accepted; supersedes [ADR 23](0023-what-an-agent-may-install-without.md), amends
  [ADR 19](0019-no-nightly-agents-publish-and-install.md)
- **Date:** 2026-12-30
- **Decided by:** Owner, in a request to the agent (2026-12-30): "always install fw to my machine without asking", and "no
  longer check for me unplugging the machine from wall etc."

## Context

Under ADR 23 an install waited for the owner's yes when the build changed a file on a list of paths. The list had grown to
all of the fork's display code, so nearly every install waited. Flashing over a cable waited for the owner every time, and
the rules had agents ask whether the machine was unplugged and remind of cables. The owner knows the electrical side of
the machine and found the questions pointless.

## Decision

- **An agent installs firmware on the owner's machine without asking**, on both boards, whatever the build changes, over
  Wi-Fi, USB or the ST-Link. If a process is running (brew, steam, hot water, flush, calibration), the agent waits for the end.
  Afterwards it says what both boards run.
- **Mains power, unplugging, wiring and other electrical safety at the owner's machine are the owner's alone.** An agent
  does not ask about them, remind of them, check them or hold work back for them unless the owner asks.

## Consequences

- `install_needs_owner.py` is gone. Its list of paths is now `MACHINE_PATHS` in `fork/scripts/ci/conflict_guard.py`, which
  still leaves merge conflicts in that code to a person ([ADR 49](0049-a-workflow-resolves-merge-conflicts.md)).
- Nothing changes in the firmware: its stops must not be weakened (AGENTS.md hard rule 1), and the reviews and tests before
  a merge stay. A build installed from a branch has not been through them.
- [mains-test-rules.md](../safety/mains-test-rules.md) and the install guide stay for other people.
- A cable flash may now happen with mains on. While the chip is held in reset the valve can then open on a BlackPill with an
  LED on PC13 (H-04 in the [hazard log](../safety/hazard-log.md)). Whether mains is off is the owner's call.
- Publishing a release still happens only when the owner asks.
