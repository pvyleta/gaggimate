// Part of the machine sim, stage 4b of fork/docs/side-quests/SQ-07-simulate-the-machine.md; gaps G2 and G4 of
// fork/docs/side-quests/SQ-07/stage-3-feasibility.md section 5.
// The STM32F411's reset and clock control (RCC) for Renode 1.17.1, in place of the stock
// STM32F4_RCC. Renode compiles this file at load time (`include @GaggiF411Rcc.cs`). Registers as RM0383 section 6.3; the
// stock model (renode-infrastructure 137582ff, MIT licence, Copyright (c) 2010-2026 Antmicro) was the starting point.
//
// G2, reset flags (RCC_CSR bits 25 to 31): power-on gives PORRSTF, PINRSTF and BORRSTF (the reset value, 0x0E000000).
// Every later reset adds its own flag and PINRSTF, because the chip drives NRST low for every internal reset; the flags
// stay until software writes RMVF. A system reset does not clear them. The two internal resets arrive as GPIO inputs:
//   0  SYSRESETREQ, from the NVIC's SystemResetRequest (the NVIC then leaves the reset to this model): SFTRSTF
//   1  the independent watchdog's reset (models/GaggiF411Iwdg.cs): IWDGRSTF
// Any other machine reset (the monitor's `machine Reset`, a reset injected by a test) counts as the reset pin: PINRSTF.
//
// G4, clocks: SYSCLK follows CR, PLLCFGR and CFGR (HSI 16 MHz, the BlackPill's 25 MHz crystal, or the PLL), and HCLK follows
// HPRE. On every change the SysTick (the NVIC's frequency), the DWT cycle counter and the CPU's instruction rate (one
// instruction per HCLK cycle, as the stage 3 set-up assumed at 96 MHz) are set to HCLK, so the bootloader's update mode at
// 25 MHz and the application at 96 MHz both count time as the chip does. SW only takes effect once the chosen source is
// ready (SWS follows); HSE and the PLL are ready as soon as they are switched on (the chip takes about 2 ms and 0.1 ms).
// Not followed: the APB timers and the UARTs, whose frequencies stay as the platform file sets them (the application sets
// 96 MHz before it starts TIM3, and Renode's UART does not time bytes by the baud rate).
//
// Not modelled: the backup domain reset (BDRST) and LSE timing, clock security, the RCC interrupts, the RTC's clock gate
// (the stock model unmapped the RTC, and with it the backup registers, while RTCEN was 0; on the chip RTCEN only stops the
// RTC's clock).
using System;

using Antmicro.Renode.Core;
using Antmicro.Renode.Core.Structure.Registers;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.CPU;

namespace Antmicro.Renode.Peripherals.Miscellaneous
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class GaggiF411Rcc : BasicDoubleWordPeripheral, IKnownSize, IGPIOReceiver
    {
        public GaggiF411Rcc(IMachine machine, IHasFrequency nvic = null, IHasFrequency dwt = null, BaseCPU cpu = null,
            ulong hseFrequency = 25000000, ulong hsiFrequency = 16000000) : base(machine)
        {
            this.nvic = nvic;
            this.dwt = dwt;
            this.cpu = cpu;
            this.hseFrequency = hseFrequency;
            this.hsiFrequency = hsiFrequency;
            resetFlags = PowerOnFlags;
            DefineRegisters();
            Reset();
            // The NVIC and the DWT set their own frequency back when they reset; set it again once every part has reset.
            machine.MachineReset += _ => UpdateClocks(force: true);
        }

        public override void Reset()
        {
            base.Reset();
            resetFlags |= pendingCause ?? PinResetFlag;
            pendingCause = null;
            clockSource = ClockSource.Hsi;
            UpdateClocks(force: true);
        }

        public void OnGPIO(int number, bool value)
        {
            if(!value)
            {
                return;
            }
            switch(number)
            {
            case SystemResetInput:
                RequestReset(SoftwareResetFlag, "SYSRESETREQ: software reset");
                break;
            case WatchdogResetInput:
                RequestReset(WatchdogResetFlag, "independent watchdog reset");
                break;
            default:
                this.Log(LogLevel.Warning, "GPIO {0} is not connected to anything in the RCC", number);
                break;
            }
        }

        // SYSCLK and HCLK as the registers set them now, in Hz (monitor: rcc SystemClock).
        public ulong SystemClock => SystemClockFor(clockSource);

        public ulong HClock => SystemClock >> AhbShift((uint)ahbPrescaler.Value);

        public long Size => 0x400;

        private void RequestReset(uint flag, string why)
        {
            pendingCause = (pendingCause ?? 0) | flag | PinResetFlag;
            resetFlags |= flag | PinResetFlag;
            this.Log(LogLevel.Info, "{0}: RCC_CSR reset flags now 0x{1:X8}", why, resetFlags);
            machine.RequestReset();
        }

        private ulong SystemClockFor(ClockSource source)
        {
            switch(source)
            {
            case ClockSource.Hse:
                return hseFrequency;
            case ClockSource.Pll:
                return PllClock();
            default:
                return hsiFrequency;
            }
        }

        // PLL output: (input / PLLM) x PLLN / PLLP, with PLLP 2, 4, 6 or 8. 0 when PLLM or PLLN is out of range (RM0383 6.3.2).
        private ulong PllClock()
        {
            var m = pllM.Value;
            var n = pllN.Value;
            if(m < 2 || n < 50 || n > 432)
            {
                return 0;
            }
            var input = pllSource.Value ? hseFrequency : hsiFrequency;
            return input / m * n / (2 * (pllP.Value + 1));
        }

        private bool IsReady(ClockSource source)
        {
            switch(source)
            {
            case ClockSource.Hse:
                return hseOn.Value;
            case ClockSource.Pll:
                return PllLocked && PllClock() > 0;
            case ClockSource.Hsi:
                return hsiOn.Value;
            default:
                return false;
            }
        }

        // The PLL locks only with its input running: PLLRDY stays 0 while PLLSRC's oscillator is off.
        private bool PllLocked => pllOn.Value && (pllSource.Value ? hseOn.Value : hsiOn.Value);

        private static int AhbShift(uint hpre)
        {
            // HPRE: 0xxx no division, 1000 /2, 1001 /4, 1010 /8, 1011 /16, 1100 /64, 1101 /128, 1110 /256, 1111 /512.
            return hpre < 8 ? 0 : hpre < 12 ? (int)hpre - 7 : (int)hpre - 6;
        }

        private void UpdateClocks(bool force = false)
        {
            var wanted = (ClockSource)systemClockSwitch.Value;
            if(wanted != clockSource && IsReady(wanted))
            {
                clockSource = wanted;
            }
            else if(!IsReady(clockSource) && clockSource != ClockSource.Hsi)
            {
                // A source switched off while in use: the chip falls back to the HSI only through the clock security
                // system; keep the old frequency and say so.
                this.Log(LogLevel.Warning, "the system clock's source ({0}) was switched off", clockSource);
            }

            var hclk = HClock;
            if(!force && hclk == appliedHclk)
            {
                return;
            }
            appliedHclk = hclk;
            if(hclk == 0)
            {
                this.Log(LogLevel.Warning, "HCLK would be 0 Hz: clocks left as they were");
                return;
            }
            this.Log(LogLevel.Info, "SYSCLK {0} Hz from {1}, HCLK {2} Hz: SysTick, DWT and the CPU follow", SystemClock, clockSource, hclk);
            if(nvic != null)
            {
                nvic.Frequency = hclk;
            }
            if(dwt != null)
            {
                dwt.Frequency = hclk;
            }
            if(cpu != null)
            {
                cpu.PerformanceInMips = (uint)Math.Max(1, (hclk + 500000) / 1000000);
            }
        }

        private void DefineRegisters()
        {
            Registers.ClockControl.Define(this, 0x81)
                .WithFlag(0, out hsiOn, name: "HSION")
                .WithFlag(1, FieldMode.Read, valueProviderCallback: _ => hsiOn.Value, name: "HSIRDY")
                .WithReservedBits(2, 1)
                .WithValueField(3, 5, name: "HSITRIM")
                .WithValueField(8, 8, FieldMode.Read, valueProviderCallback: _ => 0x80, name: "HSICAL")
                .WithFlag(16, out hseOn, name: "HSEON")
                .WithFlag(17, FieldMode.Read, valueProviderCallback: _ => hseOn.Value, name: "HSERDY")
                .WithFlag(18, name: "HSEBYP")
                .WithFlag(19, name: "CSSON")
                .WithReservedBits(20, 4)
                .WithFlag(24, out pllOn, name: "PLLON")
                .WithFlag(25, FieldMode.Read, valueProviderCallback: _ => PllLocked, name: "PLLRDY")
                .WithFlag(26, out var pllI2sOn, name: "PLLI2SON")
                .WithFlag(27, FieldMode.Read, valueProviderCallback: _ => pllI2sOn.Value, name: "PLLI2SRDY")
                .WithReservedBits(28, 4)
                .WithWriteCallback((_, __) => UpdateClocks());

            Registers.PllConfiguration.Define(this, 0x24003010)
                .WithValueField(0, 6, out pllM, name: "PLLM")
                .WithValueField(6, 9, out pllN, name: "PLLN")
                .WithReservedBits(15, 1)
                .WithValueField(16, 2, out pllP, name: "PLLP")
                .WithReservedBits(18, 4)
                .WithFlag(22, out pllSource, name: "PLLSRC")
                .WithReservedBits(23, 1)
                .WithValueField(24, 4, name: "PLLQ")
                .WithValueField(28, 4, name: "RESERVED") // reads 0x2 out of reset; STM32duino writes it back
                .WithWriteCallback((_, __) => UpdateClocks());

            Registers.ClockConfiguration.Define(this)
                .WithValueField(0, 2, out systemClockSwitch, name: "SW")
                .WithValueField(2, 2, FieldMode.Read, valueProviderCallback: _ => (ulong)clockSource, name: "SWS")
                .WithValueField(4, 4, out ahbPrescaler, name: "HPRE")
                .WithReservedBits(8, 2)
                .WithValueField(10, 3, name: "PPRE1")
                .WithValueField(13, 3, name: "PPRE2")
                .WithValueField(16, 5, name: "RTCPRE")
                .WithValueField(21, 2, name: "MCO1")
                .WithFlag(23, name: "I2SSRC")
                .WithValueField(24, 3, name: "MCO1PRE")
                .WithValueField(27, 3, name: "MCO2PRE")
                .WithValueField(30, 2, name: "MCO2")
                .WithWriteCallback((_, __) => UpdateClocks());

            // Kept as written: interrupts, peripheral resets and clock enables have no effect in the sim.
            Registers.ClockInterrupt.Define(this).WithValueField(0, 32, name: "RCC_CIR");
            Registers.Ahb1Reset.Define(this).WithValueField(0, 32, name: "RCC_AHB1RSTR");
            Registers.Ahb2Reset.Define(this).WithValueField(0, 32, name: "RCC_AHB2RSTR");
            Registers.Apb1Reset.Define(this).WithValueField(0, 32, name: "RCC_APB1RSTR");
            Registers.Apb2Reset.Define(this).WithValueField(0, 32, name: "RCC_APB2RSTR");
            Registers.Ahb1Enable.Define(this).WithValueField(0, 32, name: "RCC_AHB1ENR");
            Registers.Ahb2Enable.Define(this).WithValueField(0, 32, name: "RCC_AHB2ENR");
            Registers.Apb1Enable.Define(this).WithValueField(0, 32, name: "RCC_APB1ENR");
            Registers.Apb2Enable.Define(this).WithValueField(0, 32, name: "RCC_APB2ENR");
            Registers.Ahb1LowPowerEnable.Define(this, 0x0061900F).WithValueField(0, 32, name: "RCC_AHB1LPENR");
            Registers.Ahb2LowPowerEnable.Define(this, 0x00000080).WithValueField(0, 32, name: "RCC_AHB2LPENR");
            Registers.Apb1LowPowerEnable.Define(this, 0x00E2C80F).WithValueField(0, 32, name: "RCC_APB1LPENR");
            Registers.Apb2LowPowerEnable.Define(this, 0x00077930).WithValueField(0, 32, name: "RCC_APB2LPENR");

            // The backup domain: a system reset leaves it alone.
            Registers.BackupDomainControl.Define(this)
                .WithFlag(0, out var lseOn, name: "LSEON", softResettable: false)
                .WithFlag(1, FieldMode.Read, valueProviderCallback: _ => lseOn.Value, name: "LSERDY")
                .WithFlag(2, name: "LSEBYP", softResettable: false)
                .WithFlag(3, name: "LSEMOD", softResettable: false)
                .WithReservedBits(4, 4)
                .WithValueField(8, 2, name: "RTCSEL", softResettable: false)
                .WithReservedBits(10, 5)
                .WithFlag(15, name: "RTCEN", softResettable: false)
                .WithFlag(16, name: "BDRST", softResettable: false)
                .WithReservedBits(17, 15);

            Registers.ControlAndStatus.Define(this)
                .WithFlag(0, out var lsiOn, name: "LSION")
                .WithFlag(1, FieldMode.Read, valueProviderCallback: _ => lsiOn.Value, name: "LSIRDY")
                .WithReservedBits(2, 22)
                .WithFlag(24, FieldMode.Read | FieldMode.Write, valueProviderCallback: _ => false, name: "RMVF",
                    writeCallback: (_, value) =>
                    {
                        if(value)
                        {
                            this.Log(LogLevel.Debug, "RMVF: reset flags 0x{0:X8} cleared", resetFlags);
                            resetFlags = 0;
                        }
                    })
                .WithValueField(25, 7, FieldMode.Read, valueProviderCallback: _ => resetFlags >> 25, name: "RSTF");

            Registers.SpreadSpectrum.Define(this).WithValueField(0, 32, name: "RCC_SSCGR");
            Registers.PllI2sConfiguration.Define(this, 0x24003000).WithValueField(0, 32, name: "RCC_PLLI2SCFGR");
            Registers.DedicatedClocks.Define(this).WithValueField(0, 32, name: "RCC_DCKCFGR");
        }

        private IFlagRegisterField hsiOn;
        private IFlagRegisterField hseOn;
        private IFlagRegisterField pllOn;
        private IValueRegisterField pllM;
        private IValueRegisterField pllN;
        private IValueRegisterField pllP;
        private IFlagRegisterField pllSource;
        private IValueRegisterField systemClockSwitch;
        private IValueRegisterField ahbPrescaler;

        private uint resetFlags;
        private uint? pendingCause;
        private ClockSource clockSource;
        private ulong appliedHclk;

        private readonly IHasFrequency nvic;
        private readonly IHasFrequency dwt;
        private readonly BaseCPU cpu;
        private readonly ulong hseFrequency;
        private readonly ulong hsiFrequency;

        private const int SystemResetInput = 0;
        private const int WatchdogResetInput = 1;
        private const uint PinResetFlag = 1u << 26;      // PINRSTF
        private const uint SoftwareResetFlag = 1u << 28; // SFTRSTF
        private const uint WatchdogResetFlag = 1u << 29; // IWDGRSTF
        private const uint PowerOnFlags = 0x0E000000;    // BORRSTF, PINRSTF, PORRSTF: RCC_CSR's reset value

        private enum ClockSource
        {
            Hsi = 0,
            Hse = 1,
            Pll = 2,
        }

        private enum Registers
        {
            ClockControl = 0x00,        // RCC_CR
            PllConfiguration = 0x04,    // RCC_PLLCFGR
            ClockConfiguration = 0x08,  // RCC_CFGR
            ClockInterrupt = 0x0C,      // RCC_CIR
            Ahb1Reset = 0x10,           // RCC_AHB1RSTR
            Ahb2Reset = 0x14,           // RCC_AHB2RSTR
            Apb1Reset = 0x20,           // RCC_APB1RSTR
            Apb2Reset = 0x24,           // RCC_APB2RSTR
            Ahb1Enable = 0x30,          // RCC_AHB1ENR
            Ahb2Enable = 0x34,          // RCC_AHB2ENR
            Apb1Enable = 0x40,          // RCC_APB1ENR
            Apb2Enable = 0x44,          // RCC_APB2ENR
            Ahb1LowPowerEnable = 0x50,  // RCC_AHB1LPENR
            Ahb2LowPowerEnable = 0x54,  // RCC_AHB2LPENR
            Apb1LowPowerEnable = 0x60,  // RCC_APB1LPENR
            Apb2LowPowerEnable = 0x64,  // RCC_APB2LPENR
            BackupDomainControl = 0x70, // RCC_BDCR
            ControlAndStatus = 0x74,    // RCC_CSR
            SpreadSpectrum = 0x80,      // RCC_SSCGR
            PllI2sConfiguration = 0x84, // RCC_PLLI2SCFGR
            DedicatedClocks = 0x8C,     // RCC_DCKCFGR
        }
    }
}
