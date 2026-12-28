# Fixes offered to Renode

Bugs in Renode's STM32F4 models that the sim's own models (`../models/`) work around. When a fix is in a Renode release that
the sim uses, check whether its model here can go.

| Bug | Upstream | Our model |
|---|---|---|
| A circular DMA stream stops after one buffer | [issue 1205](https://github.com/renode/renode/issues/1205), [our PR 348](https://github.com/renode/renode-infrastructure/pull/348) | `GaggiF411Dma.cs` |
| `EN` stays set after a normal DMA transfer | [issue 986](https://github.com/renode/renode/issues/986), [PR 242](https://github.com/renode/renode-infrastructure/pull/242) by others | `GaggiF411Dma.cs` |
| A re-enabled DMA stream goes on from its old offset | [issue 1045](https://github.com/renode/renode/issues/1045), [PR 281](https://github.com/renode/renode-infrastructure/pull/281) by others | `GaggiF411Dma.cs` |
| Flash sectors 4 and 5 have the wrong size | [issue 1206](https://github.com/renode/renode/issues/1206), [our PR 349](https://github.com/renode/renode-infrastructure/pull/349) | `GaggiF411Flash.cs` |
| A timer's `EGR.UG` does not load a preloaded `ARR` | [issue 1000](https://github.com/renode/renode/issues/1000), [our PR 350](https://github.com/renode/renode-infrastructure/pull/350) | `GaggiF411Timer.cs` |
| `RCC_CSR` reset flags are not kept, and the watchdog does not set `IWDGRSTF` | [PR 253](https://github.com/renode/renode-infrastructure/pull/253) by others | `GaggiF411Rcc.cs`, `GaggiF411Iwdg.cs` |

- Our PR 348 is not the code in `GaggiF411Dma.cs`: it only adds the reload, and keeps the count from the last write to
  `SxNDTR` instead of the count at enable.
- The pull requests come with their own unit tests. The sim's Robot tests have not run with them.
