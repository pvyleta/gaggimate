**Title:** STM32DMA: circular mode is not modelled, and EN stays set at the end of a transfer

**Renode:** 1.17.1 (renode-infrastructure `137582ff`), `src/Emulator/Peripherals/Peripherals/DMA/STM32DMA.cs`

`CIRC` (bit 8 of `DMA_SxCR`) is a tag. When `NDTR` reaches 0 the stream stays enabled with `NDTR` at 0, and every later
request is dropped with "Attempting to create DMA request with no data to send". On the chip:

- in circular mode, `NDTR` reloads with the value programmed before the stream was enabled, and the memory and
  peripheral addresses start again from `SxM0AR` and `SxPAR`; the stream goes on (RM0383 / RM0090, DMA, "Circular mode");
- in normal mode, the hardware clears `EN` at the end of the transfer (`DMA_SxCR`, `EN`).

So the common receive ring, a UART feeding a buffer by DMA in circular mode (as `HAL_UART_Receive_DMA` with
`DMA_CIRCULAR` sets it up), receives one buffer's worth and then nothing.

A smaller one in the same place: enabling a stream again went on from the offset where the previous transfer on that
stream stopped, instead of from the programmed addresses.

**Fix:** the attached patch. It keeps the count programmed at enable time, reloads it and the address offset at the end
of a circular transfer, clears `EN` at the end of a normal one, and starts every enabled stream from its programmed
addresses. Memory-to-memory transfers are left as they were (circular mode does not apply to them).

Tested with an STM32F411 bootloader that receives a UART by DMA1 stream 5 into a 4 KB circular ring: 12,285 bytes
followed by a frame that crosses the end of the ring for the third time arrive intact, and `NDTR` matches the ring's
write position, in Renode 1.17.1 with this model loaded at run time.

Not covered, as before: the half-transfer flag, FIFO errors, double-buffer mode.
