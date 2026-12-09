// Part of the machine sim, stage 4b of docs/fork/side-quests/SQ-07-simulate-the-machine.md; gap G2 of
// docs/fork/side-quests/SQ-07/stage-3-feasibility.md section 5.
// The STM32F411's independent watchdog (IWDG) for Renode 1.17.1, in place of the stock
// STM32_IndependentWatchdog. Renode compiles this file at load time (`include @GaggiF411Iwdg.cs`). Based on Renode's
// STM32_IndependentWatchdog.cs (renode-infrastructure 137582ff, MIT licence, Copyright (c) 2010-2026 Antmicro).
//
// The one change that matters: when the counter runs out, the reset goes out on ResetRequest, wired to the RCC model
// (models/GaggiF411Rcc.cs), which sets IWDGRSTF before it resets the machine. The stock model reset the machine directly,
// so the reset looked like any other (stage-3-feasibility.md, G2) and the bootloader never counted a failed trial. With
// ResetRequest unconnected it resets the machine itself, as the stock model did.
//
// As the chip (RM0383 section 17): KR 0xCCCC starts it, 0xAAAA reloads it from RLR, 0x5555 unlocks PR and RLR until the
// next key; the counter counts LSI cycles divided by 4 << PR. The F411 has no window register. A system reset stops it (the
// software watchdog option, WDG_SW = 1, as the BlackPill ships). The LSI is the platform file's frequency, 32 kHz typical:
// the chip's runs at 17 to 47 kHz (DS10314 Table 40), so only the typical timeout is modelled. PVU and RVU always read 0
// (the chip sets them for up to 5 LSI cycles after a write). PR and RLR take effect at once rather than at the next reload.
using System;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Timers
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class GaggiF411Iwdg : BasicDoubleWordPeripheral, IKnownSize
    {
        public GaggiF411Iwdg(IMachine machine, ulong frequency = 32000) : base(machine)
        {
            counter = new LimitTimer(machine.ClockSource, frequency, this, "IWDG", Ticks(ResetReload), workMode: WorkMode.OneShot,
                enabled: false, eventEnabled: true, autoUpdate: true, divider: ResetDivider);
            counter.LimitReached += Expired;
            DefineRegisters();
            Reset();
        }

        public override void Reset()
        {
            base.Reset();
            counter.Reset();
            unlocked = false;
            prescaler = 0;
            reload = ResetReload;
            ResetRequest.Unset();
        }

        // To the RCC model's watchdog input.
        public GPIO ResetRequest { get; } = new GPIO();

        public long Size => 0x400;

        private void Expired()
        {
            this.Log(LogLevel.Info, "the watchdog ran out: reset");
            if(ResetRequest.IsConnected)
            {
                ResetRequest.Set();
            }
            else
            {
                machine.RequestReset();
            }
        }

        private void DefineRegisters()
        {
            Registers.Key.Define(this)
                .WithValueField(0, 16, FieldMode.Write, writeCallback: (_, value) =>
                {
                    unlocked = false;
                    switch(value)
                    {
                    case ReloadKey:
                        counter.Limit = Ticks(reload);
                        break;
                    case StartKey:
                        if(!counter.Enabled)
                        {
                            counter.Limit = Ticks(ResetReload); // the first count runs from 0xFFF, whatever RLR holds
                            counter.Enabled = true;
                            this.Log(LogLevel.Debug, "started");
                        }
                        break;
                    case UnlockKey:
                        unlocked = true;
                        break;
                    }
                }, name: "KEY")
                .WithReservedBits(16, 16);

            // PR and RLR read back what the watchdog uses: a write while they are locked changes neither.
            Registers.Prescaler.Define(this)
                .WithValueField(0, 3, valueProviderCallback: _ => prescaler, writeCallback: (_, value) =>
                {
                    if(!unlocked)
                    {
                        this.Log(LogLevel.Warning, "IWDG_PR written while locked: ignored");
                        return;
                    }
                    prescaler = (uint)value;
                    counter.Divider = Math.Min(256ul, 4ul << (int)value);
                }, name: "PR")
                .WithReservedBits(3, 29);

            Registers.Reload.Define(this, ResetReload)
                .WithValueField(0, 12, valueProviderCallback: _ => reload, writeCallback: (_, value) =>
                {
                    if(!unlocked)
                    {
                        this.Log(LogLevel.Warning, "IWDG_RLR written while locked: ignored");
                        return;
                    }
                    reload = (uint)value;
                }, name: "RL")
                .WithReservedBits(12, 20);

            Registers.Status.Define(this)
                .WithFlag(0, FieldMode.Read, valueProviderCallback: _ => false, name: "PVU")
                .WithFlag(1, FieldMode.Read, valueProviderCallback: _ => false, name: "RVU")
                .WithReservedBits(2, 30);
        }

        private bool unlocked;
        private uint prescaler;
        private uint reload;

        // The counter runs down from RL through 0, so a timeout is RL + 1 prescaled ticks: 4 << PR x (RL + 1) LSI cycles
        // (RM0383's table of IWDG timeouts at 32 kHz: 125 us for PR 0 and RL 0, 512 ms for PR 0 and RL 0xFFF).
        private static ulong Ticks(uint reloadValue) => reloadValue + 1ul;

        private readonly LimitTimer counter;

        private const uint ResetReload = 0xFFF;
        private const ulong ResetDivider = 4;
        private const ulong UnlockKey = 0x5555;
        private const ulong ReloadKey = 0xAAAA;
        private const ulong StartKey = 0xCCCC;

        private enum Registers
        {
            Key = 0x0,       // IWDG_KR
            Prescaler = 0x4, // IWDG_PR
            Reload = 0x8,    // IWDG_RLR
            Status = 0xC,    // IWDG_SR
        }
    }
}
