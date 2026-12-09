// SQ-07 stage 3 trial: a MAX31855 thermocouple amplifier for Renode, read the way the controller reads it, by software SPI
// on three GPIOs (Gaggiuino V3: PA6 = CS, PA5 = SCK, PB4 = MISO; RobTillaart MAX31855 library: CS low, then 32 times
// "SCK low, read MISO, SCK high"). Renode compiles this file at load time (`include @GaggiMax31855.cs`).
//
// Inputs: 0 = CS, 1 = SCK. Output: MISO. The temperatures and the fault are properties, settable from the monitor or a
// Python script (the plant, GaggiPlant.cs, sets Temperature from its boiler every 10 ms: set its BoilerC instead):
//   gpioPortA.max31855 Fault 1
// Frame layout (MAX31855 datasheet): D31-18 thermocouple, signed, 0.25 C; D16 fault; D15-4 cold junction, signed, 0.0625 C;
// D2 short to VCC, D1 short to GND, D0 open circuit. D17 and D3 are reserved, always 0.
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;

namespace Antmicro.Renode.Peripherals.Sensors
{
    public class GaggiMax31855 : IGPIOReceiver
    {
        public GaggiMax31855()
        {
            MISO = new GPIO();
            Reset();
        }

        public void Reset()
        {
            chipSelected = false;
            clock = false;
            bit = 31;
            MISO.Unset();
        }

        public void OnGPIO(int number, bool value)
        {
            if(number == 0)
            {
                var selected = !value; // CS is active low
                if(selected && !chipSelected)
                {
                    frame = BuildFrame();
                    bit = 31;
                    Drive();
                }
                chipSelected = selected;
            }
            else if(number == 1)
            {
                // The library reads MISO while SCK is low and raises SCK after the read: move to the next bit on the rising edge.
                if(chipSelected && value && !clock && bit > 0)
                {
                    bit--;
                    Drive();
                }
                clock = value;
            }
        }

        public double Temperature { get; set; } = 25.0;

        public double ColdJunction { get; set; } = 25.0;

        // 0 = no fault; else D0 (open circuit), D1 (short to GND) or D2 (short to VCC), with D16 set.
        public uint Fault { get; set; }

        public GPIO MISO { get; }

        private uint BuildFrame()
        {
            var thermocouple = (uint)((int)Math.Round(Temperature * 4.0) & 0x3FFF);
            var coldJunction = (uint)((int)Math.Round(ColdJunction * 16.0) & 0x0FFF);
            var result = (thermocouple << 18) | (coldJunction << 4);
            if(Fault != 0)
            {
                result |= (1u << 16) | (Fault & 0x7u);
            }
            return result;
        }

        private void Drive()
        {
            MISO.Set(((frame >> bit) & 1u) != 0);
        }

        private bool chipSelected;
        private bool clock;
        private int bit;
        private uint frame;
    }
}
