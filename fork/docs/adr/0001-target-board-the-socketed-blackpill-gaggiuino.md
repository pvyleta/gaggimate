# 1. Target board: the socketed-BlackPill Gaggiuino PCB v3

- **Status:** Accepted
- **Date:** 2026-12-05
- **Decided by:** Owner
- **Was:** D-01 in the ledger

## Context

GaggiMate's controller firmware has one configuration per supported board, and none of them is a Gaggiuino board. The
owner's machine runs a Gaggiuino board, so the first question of the port was which one. Search results disagreed on
whether "v3" means a socketed or a soldered-on microcontroller. The V3 schematic settles it for that design: it draws
the BlackPill as a part of its own, on two 1x20 headers. Later revisions are not drop-in: community listings say that
PCB v3.1 and v4 have the STM32 soldered on (UNVERIFIED). The owner confirmed that their board is the socketed v3
([gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md#11-identity-and-revision)).

## Decision

The fork targets one board: the owner's Gaggiuino PCB v3, with its STM32F411 BlackPill in a socket.

## Consequences

Every later decision (the BlackPill controller, the pin map, the V3 configuration) is for this board and no other. A
different board or revision is not supported. The board's facts are in
[gaggiuino-v3-board.md](../hardware/gaggiuino-v3-board.md).
