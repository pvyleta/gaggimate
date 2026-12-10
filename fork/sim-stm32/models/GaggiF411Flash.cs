// Part of the machine sim, stage 4b of fork/docs/side-quests/SQ-07-simulate-the-machine.md; gap G1 of
// fork/docs/side-quests/SQ-07/stage-3-feasibility.md section 5.
// The STM32F411's flash interface for Renode 1.17.1, in place of the stock STM32F4_FlashController.
// Renode compiles this file at load time (`include @GaggiF411Flash.cs`). Based on Renode's STM32F4_FlashController.cs
// (renode-infrastructure 137582ff, MIT licence, Copyright (c) 2010-2026 Antmicro); the changes are what an update test hits:
//
// - The F411's sector table (RM0383 3.3): 16, 16, 16, 16, 64, 128, 128, 128 KB. The stock table is the F42x/F43x one with
//   sector 4 at 16 KB and sector 5 at 64 KB, which left 0x14000-0x1FFFF and 0x30000-0x3FFFF unerased.
// - Erase and program take time in virtual time: BSY stays set for the datasheet's typical time (DS10314 Rev 8 Table 45,
//   as firmware-update.md 13.1 records it), then EOP (with EOPIE) and the memory change. At x32: a word 16 us, a 16 KB sector 250 ms, 64 KB 550 ms,
//   128 KB 1 s, mass erase 4 s (VERIFIED). At x8 and x16 the times are longer; the values below other than 128 KB at x16
//   (1.3 s, VERIFIED) are UNVERIFIED. The firmware uses x32 only.
// - CPU writes to flash go through this model while the interface is unlocked (InterceptCpuWrites, called from the platform
//   file's init section). A write lands only while PG is set, the access size matches PSIZE, the row is not crossed and the
//   sector is not write-protected; otherwise the chip's flag is set (PGSERR, PGPERR, PGAERR, WRPERR) and flash keeps its
//   old value. A write can only clear bits (new = old AND value), as on the chip: writing over unerased flash gives a value
//   that reads back wrong, with no error flag (RM0383 3.5.4: no ECC on the F4).
// - How: tlib, Renode's CPU core, sends data accesses to pages marked "IO" through the system bus, where a write hook on the
//   flash memory gets the value first; instruction fetches stay direct. Every data read from a marked page is slow too (4x
//   slower boot with all of flash marked), so the pages are marked only while the interface is unlocked, the only time the
//   chip accepts a write. A CPU write to flash while it is locked lands unchecked (the chip ignores it and sets PGSERR).
// - Fault injection from the monitor, for stage 5's update tests: FailNextErase, FailNextProgram, ResetDuringNextErase.
// - A reset during an erase leaves the sector partly erased: the share of the erase time that had passed, from the start.
//   A reset while a word is being programmed leaves that word as it was.
//
// What it does not do (stage-3-feasibility.md, G8 and G9): flash reads do not stall during an erase or a program, and there
// are no wait states. A write while BSY is set is done once the operation ends (the chip stalls the bus until then).
// Option bytes: as the stock model (RDP and nWRP through FLASH_OPTCR, nothing kept across a machine power-off).
//
// Monitor (the platform file names it flash_controller):
//   flash_controller FailNextErase            next sector erase ends without an error but leaves one word unerased
//   flash_controller FailNextErase 0x10       next sector erase sets WRPERR (any FLASH_SR error bits) and erases nothing
//   flash_controller FailNextProgram          next word programmed keeps one bit at 1: it reads back wrong, no flag
//   flash_controller FailNextProgram 0x80     next word programmed sets PGSERR and is not written
//   (each takes a second argument: how many operations to let pass first, default 0)
//   flash_controller ResetDuringNextErase 0.5 reset the machine halfway through the next sector erase
//   flash_controller ClearFaults
//   flash_controller CountNotErased 0x4000 0x3C000     32-bit words in that flash range (offsets) that are not 0xFFFFFFFF
//   flash_controller Fill 0x4000 0x200 0      write that range (offsets) with a word, as the ST-Link would: no checks
//   flash_controller EraseCount 5             sector erases of sector 5 since the machine was created
using System;
using System.Collections.Generic;
using System.Linq;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Exceptions;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Bus.Wrappers;
using Antmicro.Renode.Peripherals.Memory;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.MTD
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class GaggiF411FlashController : STM32_FlashController, IKnownSize
    {
        public GaggiF411FlashController(IMachine machine, MappedMemory flash) : base(machine)
        {
            this.flash = flash;
            if(flash.Size < SectorOffsets[SectorCount])
            {
                throw new ConstructionException($"flash is 0x{flash.Size:X} bytes; the STM32F411 has 0x{SectorOffsets[SectorCount]:X}");
            }

            controlLock = new LockRegister(this, nameof(controlLock), ControlLockKey);
            optionControlLock = new LockRegister(this, nameof(optionControlLock), OptionLockKey);
            optionBytesRegisters = new DoubleWordRegisterCollection(this);
            eraseCounts = new int[SectorCount];

            DefineRegisters();
            Reset();
            controlLock.Locked += UpdateInterception;
            // A CPU reset may clear the marks: set them again once every part has reset.
            machine.MachineReset += _ =>
            {
                pagesMarked = false;
                UpdateInterception();
            };
        }

        public override void Reset()
        {
            if(erase != null)
            {
                InterruptErase();
            }
            if(program != null)
            {
                InterruptProgram();
            }
            base.Reset();
            controlLock.Reset();
            optionControlLock.Reset();
            generation++;
            busy = false;
            erase = null;
            program = null;
            UpdateInterception();
        }

        // Routes the CPU's writes to flash through this model while the interface is unlocked. `flashAddress` is where flash
        // sits on the system bus. Called once, from the platform file's init section.
        public void InterceptCpuWrites(ulong flashAddress)
        {
            var bus = machine.SystemBus;
            bus.SetHookBeforePeripheralWrite<byte>(flash, (value, offset) => (byte)OnCpuWrite(offset, value, 1));
            bus.SetHookBeforePeripheralWrite<ushort>(flash, (value, offset) => (ushort)OnCpuWrite(offset, value, 2));
            bus.SetHookBeforePeripheralWrite<uint>(flash, (value, offset) => (uint)OnCpuWrite(offset, value, 4));
            bus.SetHookBeforePeripheralWrite<ulong>(flash, (value, offset) => OnCpuWrite(offset, value, 8));
            this.flashAddress = flashAddress;
            intercepting = true;
            UpdateInterception();
            this.Log(LogLevel.Info, "CPU writes to flash at 0x{0:X8} go through the flash interface while it is unlocked", flashAddress);
        }

        [ConnectionRegion("optionBytes")]
        public uint ReadDoubleWordFromOptionBytes(long offset)
        {
            return optionBytesRegisters.Read(offset);
        }

        [ConnectionRegion("optionBytes")]
        public void WriteDoubleWordToOptionBytes(long offset, uint value)
        {
            // Changed through FLASH_OPTCR only.
            this.Log(LogLevel.Error, "Attempt to write 0x{0:X8} to {1} in the option bytes region", value, offset);
        }

        public override void WriteDoubleWord(long offset, uint value)
        {
            if((Registers)offset == Registers.Control && controlLock.IsLocked)
            {
                this.Log(LogLevel.Warning, "FLASH_CR is locked: write of 0x{0:X8} ignored", value);
                return;
            }
            if((Registers)offset == Registers.OptionControl && optionControlLock.IsLocked)
            {
                this.Log(LogLevel.Warning, "FLASH_OPTCR is locked: write of 0x{0:X8} ignored", value);
                return;
            }
            base.WriteDoubleWord(offset, value);
        }

        // ---- Fault injection and test helpers (monitor) --------------------------------------------------------------------

        public void FailNextErase(uint errorFlags = 0, int skip = 0)
        {
            eraseFault = new Fault { ErrorFlags = errorFlags & ErrorMask, Skip = skip };
            this.Log(LogLevel.Info, "fault armed: erase {0} from now fails ({1})", skip + 1, Describe(eraseFault));
        }

        public void FailNextProgram(uint errorFlags = 0, int skip = 0)
        {
            programFault = new Fault { ErrorFlags = errorFlags & ErrorMask, Skip = skip };
            this.Log(LogLevel.Info, "fault armed: program {0} from now fails ({1})", skip + 1, Describe(programFault));
        }

        public void ResetDuringNextErase(double fraction = 0.5, int skip = 0)
        {
            if(fraction <= 0 || fraction >= 1)
            {
                throw new RecoverableException("fraction must lie between 0 and 1");
            }
            resetFault = new Fault { Skip = skip, Fraction = fraction };
            this.Log(LogLevel.Info, "fault armed: a reset {0:0.###} of the way through erase {1} from now", fraction, skip + 1);
        }

        public void ClearFaults()
        {
            eraseFault = programFault = resetFault = null;
        }

        public long CountNotErased(long offset, long length)
        {
            CheckRange(offset, length);
            long count = 0;
            for(var at = offset & ~3L; at < offset + length; at += 4)
            {
                if(flash.ReadDoubleWord(at) != Erased)
                {
                    count++;
                }
            }
            return count;
        }

        // Writes flash directly, as a programmer over SWD would: no lock, no PG, no AND. For setting up a test.
        public void Fill(long offset, long length, uint word)
        {
            CheckRange(offset, length);
            for(var at = offset & ~3L; at < offset + length; at += 4)
            {
                flash.WriteDoubleWord(at, word);
            }
        }

        public int EraseCount(int sector)
        {
            if(sector < 0 || sector >= SectorCount)
            {
                throw new RecoverableException($"the STM32F411 has sectors 0 to {SectorCount - 1}");
            }
            return eraseCounts[sector];
        }

        public long Size => 0x400;

        // ---- Erase ---------------------------------------------------------------------------------------------------------

        private void StartErase(bool mass, uint sector)
        {
            if(busy)
            {
                this.Log(LogLevel.Warning, "STRT while BSY: ignored");
                return;
            }
            if(!mass && sector >= SectorCount)
            {
                // RM0383 lists SNB 0 to 7 only; the chip's behaviour for others is not documented.
                this.Log(LogLevel.Error, "STRT with SNB {0}: the STM32F411 has sectors 0 to 7; nothing erased", sector);
                return;
            }
            var first = mass ? 0u : sector;
            var last = mass ? SectorCount - 1 : sector;
            for(var s = first; s <= last; s++)
            {
                if(IsWriteProtected(s))
                {
                    this.Log(LogLevel.Warning, "erase of write-protected sector {0}: WRPERR", s);
                    SetErrors(WrpErr);
                    return;
                }
            }

            var duration = mass ? MassEraseTime() : SectorEraseTime(sector);
            uint errorFlags = 0;
            var stuck = false;
            if(!mass && Take(ref eraseFault))
            {
                errorFlags = lastFault.ErrorFlags;
                stuck = errorFlags == 0;
            }
            erase = new Erase { First = first, Last = last, Start = Now(), Duration = duration, ErrorFlags = errorFlags, LeaveStuckWord = stuck };
            busy = true;
            var op = ++generation;
            this.Log(LogLevel.Info, "erase {0} started: {1} ms", mass ? "of all sectors" : $"of sector {sector} ({SectorSize(sector) / 1024} KB)",
                (ulong)duration.TotalMilliseconds);
            machine.ScheduleAction(duration, _ => { if(op == generation) FinishErase(); }, "flash erase");
            if(!mass && Take(ref resetFault))
            {
                erase.ResetArmed = true;
                machine.ScheduleAction(duration * lastFault.Fraction, _ =>
                {
                    if(op == generation)
                    {
                        this.Log(LogLevel.Info, "injected fault: machine reset during the erase of sector {0}", sector);
                        machine.RequestReset();
                    }
                }, "flash erase interrupted");
            }
        }

        private void FinishErase()
        {
            var e = erase;
            erase = null;
            if(e.ErrorFlags != 0)
            {
                this.Log(LogLevel.Info, "injected fault: erase of sector {0} failed, FLASH_SR |= 0x{1:X}", e.First, e.ErrorFlags);
                EndOperation(e.ErrorFlags);
                return;
            }
            for(var s = e.First; s <= e.Last; s++)
            {
                EraseRange(SectorOffsets[s], SectorSize(s));
                eraseCounts[s]++;
            }
            if(e.LeaveStuckWord)
            {
                // The last word of the sector does not erase: it keeps one bit at 0.
                var at = SectorOffsets[e.First] + SectorSize(e.First) - 4;
                flash.WriteDoubleWord(at, Erased & ~1u);
                this.Log(LogLevel.Info, "injected fault: erase of sector {0} left the word at 0x{1:X} unerased", e.First, at);
            }
            // With the time it took, so a test need not time it from outside (a log tester's pause is not exact).
            this.Log(LogLevel.Info, "erase done: {0}, {1:0.000} ms after STRT", e.First == e.Last ? $"sector {e.First}" : "all sectors",
                (Now() - e.Start).TotalMilliseconds);
            EndOperation(0);
        }

        // A reset with an erase under way: the share of the sector that the time allowed is erased, from its start; the rest
        // keeps its old content. Neither the old image nor an erased sector, as an interrupted erase leaves the chip.
        private void InterruptErase()
        {
            var e = erase;
            if(e.ErrorFlags != 0)
            {
                // An erase injected to fail with an error flag erases nothing, interrupted or not.
                this.Log(LogLevel.Info, "reset during the erase of sector {0}, which was set to fail: nothing erased", e.First);
                return;
            }
            var done = (Now() - e.Start).Ticks / (double)e.Duration.Ticks;
            done = Math.Max(0, Math.Min(1, done));
            for(var s = e.First; s <= e.Last; s++)
            {
                var bytes = (long)(SectorSize(s) * done) & ~3L;
                EraseRange(SectorOffsets[s], bytes);
                this.Log(LogLevel.Info, "reset during the erase of sector {0}: {1} of {2} bytes erased", s, bytes, SectorSize(s));
            }
        }

        private void EraseRange(long offset, long length)
        {
            for(var done = 0L; done < length; done += EraseBlock.Length)
            {
                flash.WriteBytes(offset + done, EraseBlock, 0, (int)Math.Min(EraseBlock.Length, length - done));
            }
        }

        // ---- Program -------------------------------------------------------------------------------------------------------

        // Called for every CPU write to flash, before it lands. Returns the value flash holds afterwards.
        private ulong OnCpuWrite(long offset, ulong value, int width)
        {
            var old = Read(offset, width);
            if(busy)
            {
                // The chip stalls the bus until the operation ends; here the operation ends first.
                this.Log(LogLevel.Warning, "write to flash at 0x{0:X} while BSY: done after the operation in progress", offset);
                FinishNow();
                old = Read(offset, width);
            }
            if(!programming.Value || controlLock.IsLocked)
            {
                this.Log(LogLevel.Warning, "write of 0x{0:X} to flash at 0x{1:X} without PG set: PGSERR, not written", value, offset);
                SetErrors(PgsErr);
                return old;
            }
            if(width != 1 << (int)parallelism.Value)
            {
                this.Log(LogLevel.Warning, "{0}-byte write with PSIZE x{1}: PGPERR, not written", width, 8 << (int)parallelism.Value);
                SetErrors(PgpErr);
                return old;
            }
            if((offset % RowBytes) + width > RowBytes)
            {
                this.Log(LogLevel.Warning, "write at 0x{0:X} crosses a 128-bit row: PGAERR, not written", offset);
                SetErrors(PgaErr);
                return old;
            }
            var sector = SectorOf(offset);
            if(sector < 0 || IsWriteProtected((uint)sector))
            {
                this.Log(LogLevel.Warning, "write at 0x{0:X}: sector {1} is write-protected, WRPERR, not written", offset, sector);
                SetErrors(WrpErr);
                return old;
            }

            var result = old & value;
            uint errorFlags = 0;
            if(Take(ref programFault))
            {
                errorFlags = lastFault.ErrorFlags;
                if(errorFlags != 0)
                {
                    this.Log(LogLevel.Info, "injected fault: program at 0x{0:X} failed, FLASH_SR |= 0x{1:X}", offset, errorFlags);
                    result = old;
                }
                else
                {
                    // One bit that should go to 0 stays at 1. If none should, the word reads back as programmed anyway.
                    var cleared = old & ~value;
                    result |= cleared & (~cleared + 1);
                    this.Log(LogLevel.Info, "injected fault: program at 0x{0:X} left 0x{1:X} instead of 0x{2:X}", offset, result, old & value);
                }
            }
            if((old & value) != value)
            {
                this.Log(LogLevel.Debug, "write of 0x{0:X} over 0x{1:X} at 0x{2:X}: flash now holds 0x{3:X}", value, old, offset, result);
            }

            // The new value is visible at once: on the chip a read during programming stalls until it ends and then sees
            // the new value. What is kept is what a reset in the meantime undoes, and the error the operation ends with.
            program = new Program { Offset = offset, Width = width, Old = old, ErrorFlags = errorFlags };
            busy = true;
            var op = ++generation;
            machine.ScheduleAction(ProgramTime, _ => { if(op == generation) FinishProgram(); }, "flash program");
            return result;
        }

        private void FinishProgram()
        {
            var p = program;
            program = null;
            EndOperation(p.ErrorFlags);
        }

        // A reset while a word is being programmed: the word keeps its old value.
        private void InterruptProgram()
        {
            Write(program.Offset, program.Width, program.Old);
            this.Log(LogLevel.Info, "reset while the word at 0x{0:X} was being programmed: left as it was", program.Offset);
        }

        // Ends the operation in progress at once, the same way its scheduled end would.
        private void FinishNow()
        {
            generation++;
            if(erase != null)
            {
                if(erase.ResetArmed)
                {
                    this.Log(LogLevel.Warning, "a flash store during the erase ended it early, so its armed reset did not fire");
                }
                FinishErase();
            }
            else if(program != null)
            {
                FinishProgram();
            }
            else
            {
                EndOperation(0);
            }
        }

        private void EndOperation(uint errorFlags)
        {
            busy = false;
            if(errorFlags != 0)
            {
                SetErrors(errorFlags);
            }
            else if(endOfOperationInterruptEnable.Value)
            {
                endOfOperation.Value = true;
            }
        }

        private void SetErrors(uint flags)
        {
            if((flags & WrpErr) != 0)
            {
                writeProtectionError.Value = true;
            }
            if((flags & PgaErr) != 0)
            {
                alignmentError.Value = true;
            }
            if((flags & PgpErr) != 0)
            {
                parallelismError.Value = true;
            }
            if((flags & PgsErr) != 0)
            {
                sequenceError.Value = true;
            }
            if((flags & RdErr) != 0)
            {
                readError.Value = true;
            }
            // OPERR is set with any of the above only while ERRIE is set (RM0383 3.8.4).
            if((flags & OpErr) != 0 || errorInterruptEnable.Value)
            {
                operationError.Value = true;
            }
        }

        // ---- Helpers -------------------------------------------------------------------------------------------------------

        private void CheckRange(long offset, long length)
        {
            if(offset < 0 || offset > flash.Size || length < 0 || length > flash.Size - offset)
            {
                throw new RecoverableException($"0x{offset:X} + 0x{length:X} lies outside the flash's 0x{flash.Size:X} bytes");
            }
        }

        private void Write(long offset, int width, ulong value)
        {
            switch(width)
            {
            case 1:
                flash.WriteByte(offset, (byte)value);
                break;
            case 2:
                flash.WriteWord(offset, (ushort)value);
                break;
            case 4:
                flash.WriteDoubleWord(offset, (uint)value);
                break;
            default:
                flash.WriteQuadWord(offset, value);
                break;
            }
        }

        private ulong Read(long offset, int width)
        {
            switch(width)
            {
            case 1:
                return flash.ReadByte(offset);
            case 2:
                return flash.ReadWord(offset);
            case 4:
                return flash.ReadDoubleWord(offset);
            default:
                return flash.ReadQuadWord(offset);
            }
        }

        // The CPU's own time, not only the last synchronisation point: an operation started mid-quantum ends on time.
        private TimeInterval Now()
        {
            if(machine.SystemBus.TryGetCurrentCPU(out var cpu))
            {
                cpu.SyncTime();
            }
            return machine.ElapsedVirtualTime.TimeElapsed;
        }

        private void UpdateInterception()
        {
            var wanted = intercepting && !controlLock.IsLocked;
            if(wanted == pagesMarked)
            {
                return;
            }
            var bus = (SystemBus)machine.SystemBus;
            for(ulong page = 0; page < (ulong)flash.Size; page += PageBytes)
            {
                if(wanted)
                {
                    bus.SetPageAccessViaIo(flashAddress + page);
                }
                else
                {
                    bus.ClearPageAccessViaIo(flashAddress + page);
                }
            }
            pagesMarked = wanted;
        }

        private bool Take(ref Fault fault)
        {
            if(fault == null)
            {
                return false;
            }
            if(fault.Skip > 0)
            {
                fault.Skip--;
                return false;
            }
            lastFault = fault;
            fault = null;
            return true;
        }

        private static string Describe(Fault fault)
        {
            return fault.ErrorFlags == 0 ? "wrong data, no error flag" : $"FLASH_SR |= 0x{fault.ErrorFlags:X}";
        }

        private bool IsWriteProtected(uint sector)
        {
            // nWRPi = 0 protects sector i (SPRMOD = 0; PCROP mode is not modelled).
            return (writeProtectionRegister.Value & (1ul << (int)sector)) == 0;
        }

        private static int SectorOf(long offset)
        {
            for(var s = 0; s < SectorCount; s++)
            {
                if(offset >= SectorOffsets[s] && offset < SectorOffsets[s + 1])
                {
                    return s;
                }
            }
            return -1;
        }

        private static long SectorSize(uint sector)
        {
            return SectorOffsets[sector + 1] - SectorOffsets[sector];
        }

        private TimeInterval SectorEraseTime(uint sector)
        {
            var size = SectorSize(sector);
            var column = size == 0x4000 ? 0 : size == 0x10000 ? 1 : 2;
            return TimeInterval.FromMilliseconds(EraseMilliseconds[Math.Min((int)parallelism.Value, 2), column]);
        }

        private TimeInterval MassEraseTime()
        {
            return TimeInterval.FromMilliseconds(EraseMilliseconds[Math.Min((int)parallelism.Value, 2), 3]);
        }

        private void DefineRegisters()
        {
            Registers.AccessControl.Define(this)
                .WithValueField(0, 4, name: "LATENCY")
                .WithReservedBits(4, 4)
                .WithFlag(8, name: "PRFTEN")
                .WithFlag(9, name: "ICEN")
                .WithFlag(10, name: "DCEN")
                .WithFlag(11, FieldMode.Write, name: "ICRST")
                .WithFlag(12, FieldMode.Write, name: "DCRST")
                .WithReservedBits(13, 19);

            Registers.Key.Define(this)
                .WithValueField(0, 32, FieldMode.Write, name: "FLASH_KEYR",
                    writeCallback: (_, value) =>
                    {
                        controlLock.ConsumeValue((uint)value);
                        UpdateInterception();
                    });

            Registers.OptionKey.Define(this)
                .WithValueField(0, 32, FieldMode.Write, name: "FLASH_OPTKEYR",
                    writeCallback: (_, value) => optionControlLock.ConsumeValue((uint)value));

            Registers.Status.Define(this)
                .WithFlag(0, out endOfOperation, FieldMode.Read | FieldMode.WriteOneToClear, name: "EOP")
                .WithFlag(1, out operationError, FieldMode.Read | FieldMode.WriteOneToClear, name: "OPERR")
                .WithReservedBits(2, 2)
                .WithFlag(4, out writeProtectionError, FieldMode.Read | FieldMode.WriteOneToClear, name: "WRPERR")
                .WithFlag(5, out alignmentError, FieldMode.Read | FieldMode.WriteOneToClear, name: "PGAERR")
                .WithFlag(6, out parallelismError, FieldMode.Read | FieldMode.WriteOneToClear, name: "PGPERR")
                .WithFlag(7, out sequenceError, FieldMode.Read | FieldMode.WriteOneToClear, name: "PGSERR")
                .WithFlag(8, out readError, FieldMode.Read | FieldMode.WriteOneToClear, name: "RDERR")
                .WithReservedBits(9, 7)
                .WithFlag(16, FieldMode.Read, valueProviderCallback: _ => busy, name: "BSY")
                .WithReservedBits(17, 15);

            Registers.Control.Define(this, 0x80000000)
                .WithFlag(0, out programming, name: "PG")
                .WithFlag(1, out var sectorErase, name: "SER")
                .WithFlag(2, out var massErase, name: "MER")
                .WithValueField(3, 4, out var sectorNumber, name: "SNB")
                .WithReservedBits(7, 1)
                .WithValueField(8, 2, out parallelism, name: "PSIZE")
                .WithReservedBits(10, 6)
                .WithFlag(16, out var start, FieldMode.Read | FieldMode.Set, valueProviderCallback: _ => false, name: "STRT")
                .WithReservedBits(17, 7)
                .WithFlag(24, out endOfOperationInterruptEnable, name: "EOPIE")
                .WithFlag(25, out errorInterruptEnable, name: "ERRIE")
                .WithReservedBits(26, 5)
                // Writing 1 locks the interface, whatever the bit held before; writing 0 does nothing (only the keys unlock).
                .WithFlag(31, name: "LOCK", valueProviderCallback: _ => controlLock.IsLocked,
                    writeCallback: (_, value) =>
                    {
                        if(value)
                        {
                            controlLock.Lock();
                        }
                    })
                .WithWriteCallback((_, __) =>
                {
                    if(!start.Value)
                    {
                        return;
                    }
                    start.Value = false;
                    if(massErase.Value || sectorErase.Value)
                    {
                        StartErase(massErase.Value, (uint)sectorNumber.Value);
                    }
                    else
                    {
                        this.Log(LogLevel.Warning, "STRT with neither SER nor MER set: nothing to start");
                    }
                });

            Registers.OptionControl.Define(this, 0x0FFFAAED)
                .WithFlag(0, name: "OPTLOCK", valueProviderCallback: _ => optionControlLock.IsLocked,
                    writeCallback: (_, value) =>
                    {
                        if(value)
                        {
                            optionControlLock.Lock();
                        }
                    })
                .WithFlag(1, FieldMode.Read | FieldMode.Set, name: "OPTSTRT", changeCallback: (_, value) =>
                    {
                        if(value)
                        {
                            readProtectionOptionBytes.Value = readProtectionRegister.Value;
                            writeProtectionOptionBytes.Value = writeProtectionRegister.Value;
                        }
                    })
                .WithValueField(2, 2, name: "BOR_LEV")
                .WithReservedBits(4, 1)
                .WithValueField(5, 3, name: "USER")
                .WithValueField(8, 8, out readProtectionRegister, name: "RDP", softResettable: false)
                .WithValueField(16, 12, out writeProtectionRegister, name: "nWRP", softResettable: false)
                .WithReservedBits(28, 3)
                .WithFlag(31, name: "SPRMOD");

            OptionBytesRegisters.ReadProtectionAndUser.Define(optionBytesRegisters, 0xAAEC)
                .WithReservedBits(0, 2)
                .WithValueField(2, 2, name: "BOR_LEV")
                .WithReservedBits(4, 1)
                .WithValueField(5, 3, name: "USER")
                .WithValueField(8, 8, out readProtectionOptionBytes, name: "RDP")
                .WithReservedBits(16, 16);

            OptionBytesRegisters.WriteProtection.Define(optionBytesRegisters, 0xFFF)
                .WithValueField(0, 12, out writeProtectionOptionBytes, name: "nWRPi")
                .WithReservedBits(12, 3)
                .WithFlag(15, name: "SPRMOD")
                .WithReservedBits(16, 16);
        }

        private IFlagRegisterField endOfOperation;
        private IFlagRegisterField operationError;
        private IFlagRegisterField writeProtectionError;
        private IFlagRegisterField alignmentError;
        private IFlagRegisterField parallelismError;
        private IFlagRegisterField sequenceError;
        private IFlagRegisterField readError;
        private IFlagRegisterField programming;
        private IValueRegisterField parallelism;
        private IFlagRegisterField endOfOperationInterruptEnable;
        private IFlagRegisterField errorInterruptEnable;
        private IValueRegisterField readProtectionRegister;
        private IValueRegisterField writeProtectionRegister;
        private IValueRegisterField readProtectionOptionBytes;
        private IValueRegisterField writeProtectionOptionBytes;

        private bool busy;
        private Erase erase;
        private Program program;
        private ulong generation;
        private bool intercepting;
        private bool pagesMarked;
        private ulong flashAddress;
        private Fault eraseFault;
        private Fault programFault;
        private Fault resetFault;
        private Fault lastFault;

        private readonly MappedMemory flash;
        private readonly LockRegister controlLock;
        private readonly LockRegister optionControlLock;
        private readonly DoubleWordRegisterCollection optionBytesRegisters;
        private readonly int[] eraseCounts;

        private const uint Erased = 0xFFFFFFFF;
        private const uint SectorCount = 8;
        private const long RowBytes = 16;     // a 128-bit flash row
        private const ulong PageBytes = 0x400; // tlib's page on ARM (TARGET_PAGE_BITS 10)
        private const uint OpErr = 1u << 1;
        private const uint WrpErr = 1u << 4;
        private const uint PgaErr = 1u << 5;
        private const uint PgpErr = 1u << 6;
        private const uint PgsErr = 1u << 7;
        private const uint RdErr = 1u << 8;
        private const uint ErrorMask = OpErr | WrpErr | PgaErr | PgpErr | PgsErr | RdErr;

        private static readonly TimeInterval ProgramTime = TimeInterval.FromMicroseconds(16);
        private static readonly uint[] ControlLockKey = { 0x45670123, 0xCDEF89AB };
        private static readonly uint[] OptionLockKey = { 0x08192A3B, 0x4C5D6E7F };
        private static readonly byte[] EraseBlock = Enumerable.Repeat((byte)0xFF, 0x4000).ToArray();
        // RM0383 3.3, table 4: sector 0 starts at offset 0, sector 8 is the end of the 512 KB.
        private static readonly long[] SectorOffsets = { 0x00000, 0x04000, 0x08000, 0x0C000, 0x10000, 0x20000, 0x40000, 0x60000, 0x80000 };
        // Typical erase times in ms by PSIZE (x8, x16, x32 and x64) and by size (16 KB, 64 KB, 128 KB, mass erase).
        private static readonly ulong[,] EraseMilliseconds = { { 400, 1200, 2000, 8000 }, { 300, 700, 1300, 5500 }, { 250, 550, 1000, 4000 } };

        private class Erase
        {
            public uint First;
            public uint Last;
            public TimeInterval Start;
            public TimeInterval Duration;
            public uint ErrorFlags;
            public bool LeaveStuckWord;
            public bool ResetArmed;
        }

        private class Program
        {
            public long Offset;
            public int Width;
            public ulong Old;
            public uint ErrorFlags;
        }

        private class Fault
        {
            public uint ErrorFlags;
            public int Skip;
            public double Fraction;
        }

        [RegistersDescription]
        private enum Registers
        {
            AccessControl = 0x00, // FLASH_ACR
            Key = 0x04,           // FLASH_KEYR
            OptionKey = 0x08,     // FLASH_OPTKEYR
            Status = 0x0C,        // FLASH_SR
            Control = 0x10,       // FLASH_CR
            OptionControl = 0x14, // FLASH_OPTCR
        }

        [RegistersDescription("optionBytes")]
        private enum OptionBytesRegisters
        {
            ReadProtectionAndUser = 0x0,
            WriteProtection = 0x8,
        }
    }
}
