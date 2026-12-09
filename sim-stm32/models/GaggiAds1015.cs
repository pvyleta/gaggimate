// SQ-07 stage 3 trial: a TI ADS1015 12-bit ADC (the Gaggiuino V3's pressure ADC, U4, at 0x48 on I2C1) for Renode. Renode
// compiles this file at load time (`include @GaggiAds1015.cs`).
//
// Registers (ADS1015 datasheet, SBAS473): pointer 0 conversion, 1 config, 2 low threshold, 3 high threshold. A single-shot
// conversion starts when config is written with OS = 1 and MODE = 1; OS then reads 0 until it is done, one sample period
// later in virtual time. The controller's boot check times that period at the slowest rate to tell an ADS1015 (128 SPS,
// 7.8 ms) from an ADS1115 (8 SPS, 125 ms), so the timing is part of the model. Continuous mode (MODE = 0) always shows the
// latest input. The inputs are properties in volts, settable from the monitor or a script:
//   ads1015 Ain0 1.2
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.I2C;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Sensors
{
    public class GaggiAds1015 : II2CPeripheral
    {
        public GaggiAds1015(IMachine machine)
        {
            this.machine = machine;
            Reset();
        }

        public void Reset()
        {
            pointer = 0;
            config = DefaultConfig;
            lowThreshold = 0x8000;
            highThreshold = 0x7FFF;
            conversion = 0;
            doneAt = TimeInterval.Empty;
        }

        public void Write(byte[] data)
        {
            if(data.Length == 0 || !Answering)
            {
                return;
            }
            pointer = data[0] & 0x3;
            if(data.Length < 3)
            {
                return; // a pointer write before a read
            }
            var value = (ushort)((data[1] << 8) | data[2]);
            switch(pointer)
            {
            case 1:
                config = (ushort)(value & 0x7FFF);
                var singleShot = (value & 0x0100) != 0;
                if(singleShot && (value & 0x8000) != 0)
                {
                    StartConversion();
                }
                else if(!singleShot)
                {
                    StartConversion(); // continuous: the first result after one period
                }
                break;
            case 2:
                lowThreshold = value;
                break;
            case 3:
                highThreshold = value;
                break;
            }
        }

        public byte[] Read(int count = 1)
        {
            if(!Answering)
            {
                return new byte[Math.Max(count, 2)]; // a hung chip: config reads as busy, so no conversion ever finishes
            }
            ushort value;
            switch(pointer)
            {
            case 0:
                if(!Busy && (config & 0x0100) == 0)
                {
                    conversion = Convert(); // continuous mode follows the input
                }
                value = conversion;
                break;
            case 1:
                value = (ushort)(config | (Busy ? 0 : 0x8000));
                break;
            case 2:
                value = lowThreshold;
                break;
            default:
                value = highThreshold;
                break;
            }
            var result = new byte[Math.Max(count, 2)];
            result[0] = (byte)(value >> 8);
            result[1] = (byte)value;
            return result;
        }

        public void FinishTransmission()
        {
        }

        // T-72: false makes the chip hang: it ignores writes and every read gives 0, so the config register reads as busy and
        // no conversion ever finishes. true brings it back. Renode's I2C controller model has no way to make a transfer fail
        // (taking the device off the bus still left it answering, 2026-12-09), nor to hold SDA low, so this is the nearest
        // fault the controller can see here: its steps fail by timing out, not by an I2C error.
        public bool Answering
        {
            get => answering;
            set
            {
                answering = value;
                // Ends in " t=<virtual seconds>" like the plant's lines, so that a test can take the time from it.
                this.Log(LogLevel.Info, "{0} t={1:F9}", value ? "ADS1015 answers again" : "ADS1015 hangs", Now.TotalSeconds);
            }
        }

        public double Ain0 { get; set; } = 0.5;
        public double Ain1 { get; set; }
        public double Ain2 { get; set; }
        public double Ain3 { get; set; }

        private bool Busy => Now < doneAt;

        private TimeInterval Now => machine.ElapsedVirtualTime.TimeElapsed;

        private void StartConversion()
        {
            var rate = DataRates[(config >> 5) & 0x7];
            doneAt = Now + TimeInterval.FromMicroseconds((ulong)(1000000 / rate));
            conversion = Convert();
        }

        private ushort Convert()
        {
            var mux = (config >> 12) & 0x7;
            double volts;
            switch(mux)
            {
            case 4: volts = Ain0; break;
            case 5: volts = Ain1; break;
            case 6: volts = Ain2; break;
            case 7: volts = Ain3; break;
            case 0: volts = Ain0 - Ain1; break;
            case 1: volts = Ain0 - Ain3; break;
            case 2: volts = Ain1 - Ain3; break;
            default: volts = Ain2 - Ain3; break;
            }
            var fullScale = FullScales[(config >> 9) & 0x7];
            var code = (int)Math.Round(volts / fullScale * 2048.0);
            code = Math.Max(-2048, Math.Min(2047, code));
            return (ushort)((code & 0x0FFF) << 4); // 12 bits, left-justified
        }

        private readonly IMachine machine;
        private bool answering = true;
        private int pointer;
        private ushort config;
        private ushort lowThreshold;
        private ushort highThreshold;
        private ushort conversion;
        private TimeInterval doneAt;

        private const ushort DefaultConfig = 0x0583; // OS = 1 is added on read when idle: 0x8583 after reset
        private static readonly int[] DataRates = { 128, 250, 490, 920, 1600, 2400, 3300, 3300 };
        private static readonly double[] FullScales = { 6.144, 4.096, 2.048, 1.024, 0.512, 0.256, 0.256, 0.256 };
    }
}
