# Fixes to offer Renode (SQ-07 stage 4b)

Two of the four model gaps that stage 4b closed (stage 3, G1 and G3) are bugs in Renode's own STM32F4 models, worth offering
upstream. This folder holds the patches and an issue text for each. **Nothing has been sent: whether to open the issues or
pull requests is the owner's call**, as is anything else made public in the fork's name.

| File | What |
|---|---|
| `0001-STM32F4_FlashController-sector-table.patch` | Sectors 4 and 5 get their real sizes, 64 KB and 128 KB (2 lines). |
| `issue-stm32f4-flash-sector-table.md` | The issue text for it, and the other flash gaps the fork models but does not offer as a patch. |
| `0002-STM32DMA-circular-mode.patch` | Circular mode, EN cleared at the end of a normal transfer, a stream restarting from its programmed addresses. |
| `issue-stm32dma-circular-mode.md` | The issue text for it. |

- Both patches are against [renode-infrastructure](https://github.com/renode/renode-infrastructure) commit `137582ff`
  (2026-11-22), the sources of Renode 1.17.1. They apply with `git apply` from that repository's root; checked
  2026-12-08 on a copy of the two files. Neither was built inside Renode's own tree.
  - The DMA patch is what runs here: `models/GaggiF411Dma.cs` is the patched file under another class name, and
    `fork/scripts/sim.sh stm32 test` passes with it.
  - The flash patch has not been run at all. The sim uses `models/GaggiF411Flash.cs`, a separate model with its own
    sector table (`SectorOffsets`), not Renode's `Sectors` dictionary that the patch changes. The tests show that the
    bootloader works with the F411 layout the patch sets, not that the patched file builds or behaves.
- Licence: the patched files are Renode's, under the MIT licence. Offering the patches means licensing these changes under
  MIT, which the owner decides along with posting them.
- Before posting, check the manual references in the issue texts against the current reference manuals: this session read
  RM0383's sector layout through the fork's own code and benches (LEDGER L-165, T-32), not the PDF.
