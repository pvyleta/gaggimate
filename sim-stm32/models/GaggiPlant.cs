// SQ-07 stage 4c: the espresso machine around the simulated BlackPill, the "plant", for Renode. Renode compiles this file
// at load time (`include @GaggiPlant.cs`); gaggiuino_v3_plant.repl wires it to the pins (LEDGER section 2,
// ControllerConfig.h GAGGIUINO_V3_STM32, GaggiuinoV3Outputs.h).
//
// What it does, in virtual time:
//   - Mains zero-cross into PA0: one low pulse per half-cycle (100 per second on 50 Hz mains), falling at the zero-cross,
//     as the board's optocoupler OK1 gives it (LEDGER L-172). MainsHz = 0 is a machine without mains.
//   - Observers on the four outputs the controller drives: heater SSR1 (PA15), pump gate (PA1), valve (PC13) and the alt
//     relay SSR2 (PA8). Each change is logged with the virtual time; the pump, which PSM switches every one or two
//     half-cycles, is logged as on and off with its duty (below).
//   - A first-order boiler, heated by the heater output and cooled by the room and by the water drawn through the valve,
//     that sets the MAX31855 model's temperature. HeaterStuckOn is a heater SSR welded shut: the boiler then heats at full
//     power whatever the controller drives (SQ-07 stage 4d).
//   - A pump circuit, driven by the pump's duty and the valve, that sets the pressure transducer's voltage on the ADS1015
//     model's AIN0.
//
// Plausible, not calibrated: the constants are all in the block below, with where each comes from. A test or the monitor
// can change the ones that are properties. Log lines end in " t=<virtual seconds>", like run.sh's hooks, so a test takes
// values and times from the lines rather than from reads after a pause.
//
// The plant is the world outside the chip, so a machine reset (the watchdog, SYSRESETREQ) leaves the water hot and the
// mains on; only the outputs count as off, as the pins float off on the chip while it restarts.
using System;
using System.IO;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Sensors
{
    public class GaggiPlant : IGPIOReceiver
    {
        // --- Constants: plausible values for a Gaggia Classic with the Gaggiuino V3 board ---------------------------------
        // Room and tank water.
        private const double AmbientC = 25.0;
        private const double TankWaterC = 23.0; // what the controller's thermal feedforward assumes for incoming water
        // Boiler. The owner's heater is 1360 W (LEDGER L-167); the autotune there measured a rise of about 1.48 C/s at full
        // power, which gives the heat capacity 1360 / 1.48 = about 920 J/K. Losses: the boiler held 102.75 C at about 7 %
        // output (L-167), about 95 W over 78 K, so about 0.8 K/W; the boiler then cools with a time constant of about 12 min.
        private const double HeaterWatts = 1360.0;
        private const double BoilerJoulesPerKelvin = 920.0;
        private const double LossKelvinPerWatt = 0.8;
        private const double WaterJoulesPerGramKelvin = 4.18;
        // Pump: a vibration pump's flow falls with pressure. The owner's pump model is 10.205 ml/s at 1 bar and 5.521 ml/s at
        // 9 bar (pumpModelCoeffs, LEDGER L-172); a straight line through them, scaled by the share of half-cycles PSM lets
        // through.
        private const double PumpFlowAt1Bar = 10.205;
        private const double PumpFlowAt9Bar = 5.521;
        // Where the water goes. With the valve open it flows through a puck: 9 bar pushes about 2 ml/s through it. The
        // over-pressure valve opens at 12 bar and returns water to the tank. A little leaks back through the pump. The
        // compliance (ml per bar the circuit takes up as the pressure rises) sets how fast the pressure moves: about 1 s to 9
        // bar at full pump power.
        private const double PuckBarSecondsPerMl = 4.5;
        private const double OverPressureBar = 12.0;
        private const double OverPressureMlPerSecondBar = 10.0;
        private const double LeakMlPerSecondBar = 0.05;
        private const double ComplianceMlPerBar = 1.0;
        // Pressure transducer: 0.5 V at 0 bar to 4.5 V at 16 bar (PressureSensor's defaults).
        private const double TransducerZeroVolts = 0.5;
        private const double TransducerVoltsPerBar = 4.0 / 16.0;
        // Zero-cross pulse: the optocoupler holds PA0 low for a short while at each zero-cross.
        private const double ZeroCrossPulseSeconds = 0.001;
        // The model's step, and how often it logs a summary.
        private const double StepSeconds = 0.01;
        private const double SummarySeconds = 5.0;
        // PSM decides at every second zero-cross (every 20 ms at 50 Hz) and fires as rarely as once in 100 decisions at 1 %,
        // which leaves the gate low for 1.98 s between pulses; the pump counts as off only once the gate has stayed low
        // longer than that, with a margin.
        private const double PumpIdleSeconds = 2.5;
        // -------------------------------------------------------------------------------------------------------------------

        public GaggiPlant(IMachine machine, GaggiMax31855 thermocouple, GaggiAds1015 adc)
        {
            this.machine = machine;
            this.thermocouple = thermocouple;
            this.adc = adc;
            ZeroCross = new GPIO();
            outputs = new[]
            {
                new Output("heater", "on", "off"),
                new Output("pump", "on", "off"),
                new Output("valve", "open", "closed"),
                new Output("alt", "on", "off"),
            };
            BoilerC = AmbientC;
            MainsHz = 50;

            stepTimer = new LimitTimer(machine.ClockSource, 1000000, this, "plant step", (ulong)Math.Round(StepSeconds * 1e6),
                workMode: WorkMode.Periodic, enabled: true, eventEnabled: true);
            stepTimer.LimitReached += Step;
            zeroCrossTimer = new LimitTimer(machine.ClockSource, 1000000, this, "zero-cross", HalfCycleMicroseconds(),
                workMode: WorkMode.Periodic, enabled: true, eventEnabled: true);
            zeroCrossTimer.LimitReached += OnZeroCross;
            Publish();
        }

        // A machine reset restarts the chip, not the machine: keep the water, the pressure and the mains; the outputs count
        // as off, as the pins float off while the chip restarts.
        public void Reset()
        {
            var now = Now;
            for(var i = 0; i < outputs.Length; i++)
            {
                if(outputs[i].On)
                {
                    OnGPIO(i, false);
                }
                outputs[i].Since = now;
            }
        }

        // Inputs, from the controller's pins: 0 heater, 1 pump gate, 2 valve, 3 alt relay. All four are active high.
        public void OnGPIO(int number, bool value)
        {
            if(number < 0 || number >= outputs.Length)
            {
                this.Log(LogLevel.Warning, "no plant input {0}", number);
                return;
            }
            var output = outputs[number];
            if(output.On == value)
            {
                return;
            }
            var now = Now;
            output.Account(now);
            output.On = value;
            if(number != Pump)
            {
                Report(now, $"{output.Name} {(value ? output.OnWord : output.OffWord)}");
                return;
            }
            if(value)
            {
                if(!pumpRunning)
                {
                    pumpRunning = true;
                    pumpRunStart = now;
                    output.RunOnSeconds = 0;
                    Report(now, "pump on");
                }
            }
            else
            {
                pumpLastHigh = now;
            }
        }

        // To PA0. High between pulses (R14 pulls the pin up), low for a moment at each zero-cross.
        public GPIO ZeroCross { get; }

        // Mains frequency in Hz: two zero-crosses per cycle. 0 = no mains, as on the bench with the ST-Link alone.
        public int MainsHz
        {
            get => mainsHz;
            set
            {
                if(value < 0 || value > 1000)
                {
                    throw new ArgumentException("MainsHz must be 0 (no mains) to 1000");
                }
                mainsHz = value;
                if(zeroCrossTimer != null)
                {
                    zeroCrossTimer.Enabled = value > 0;
                    if(value > 0)
                    {
                        zeroCrossTimer.Limit = HalfCycleMicroseconds();
                    }
                }
            }
        }

        // The water in the boiler, in C; set it to start from another temperature.
        public double BoilerC
        {
            get => boilerC;
            set
            {
                boilerC = value;
                Publish();
            }
        }

        // The pressure at the transducer, in bar; set it to start from another pressure (the model moves it on from there).
        // Write this rather than the ADS1015's Ain0, which the plant overwrites at every step.
        public double PressureBar
        {
            get => pressureBar;
            set
            {
                pressureBar = Math.Max(0.0, value);
                Publish();
            }
        }

        // The heater's solid-state relay failed short, as an SSR does when it welds: with mains on, the boiler heats at full
        // power whatever PA15 says. The output is still logged as the controller drives it, and the summary's heater share
        // is the pin's. Logged as it changes.
        public bool HeaterStuckOn
        {
            get => heaterStuckOn;
            set
            {
                if(value == heaterStuckOn)
                {
                    return;
                }
                heaterStuckOn = value;
                Report(Now, value ? "heater SSR stuck on" : "heater SSR switches again");
            }
        }

        // A file that gets the plant's own lines too, stamped as run.sh's hooks stamp theirs (the run's controller log).
        public string TraceFile { get; set; }

        private void OnZeroCross()
        {
            if(!lineHigh)
            {
                // The first edge: the line has to be high before it can fall.
                ZeroCross.Set();
                lineHigh = true;
            }
            ZeroCross.Unset();
            zeroCrossCount++;
            machine.ScheduleAction(TimeInterval.FromSeconds(ZeroCrossPulseSeconds), _ => ZeroCross.Set(), "zero-cross pulse end");
        }

        private void Step()
        {
            var now = Now;
            var dt = (now - lastStep).TotalSeconds;
            lastStep = now;
            if(dt <= 0)
            {
                return;
            }
            dt = Math.Min(dt, 10 * StepSeconds);
            // Without mains the SSR and the triac have nothing to switch: the outputs are still logged, but heat nothing.
            var powered = mainsHz > 0 ? 1.0 : 0.0;
            var heaterPin = outputs[Heater].Take(now) / dt;
            var heater = powered * (heaterStuckOn ? 1.0 : heaterPin);
            var pump = powered * outputs[Pump].Take(now) / dt;
            var valve = outputs[Valve].Take(now) / dt;
            outputs[Alt].Take(now);

            // The pump circuit, in ml/s and bar.
            var pumpFlow = pump * Math.Max(0.0, PumpFlowAt1Bar - (PumpFlowAt1Bar - PumpFlowAt9Bar) * (pressureBar - 1.0) / 8.0);
            var puckFlow = valve * pressureBar / PuckBarSecondsPerMl;
            var overPressureFlow = pressureBar > OverPressureBar ? (pressureBar - OverPressureBar) * OverPressureMlPerSecondBar : 0.0;
            var leak = pressureBar * LeakMlPerSecondBar;
            pressureBar = Math.Max(0.0, pressureBar + dt * (pumpFlow - puckFlow - overPressureFlow - leak) / ComplianceMlPerBar);

            // The boiler, in W: the heater in, the room and the water drawn through the puck (replaced from the tank) out.
            var watts = heater * HeaterWatts - (boilerC - AmbientC) / LossKelvinPerWatt
                - puckFlow * WaterJoulesPerGramKelvin * (boilerC - TankWaterC);
            boilerC += dt * watts / BoilerJoulesPerKelvin;
            Publish();

            if(pumpRunning)
            {
                if(outputs[Pump].On)
                {
                    pumpLastHigh = now;
                }
                else if((now - pumpLastHigh).TotalSeconds >= PumpIdleSeconds)
                {
                    pumpRunning = false;
                    var ran = (pumpLastHigh - pumpRunStart).TotalSeconds;
                    Report(now, $"pump off (ran {ran:F2} s at {Percent(outputs[Pump].RunOnSeconds, ran)} % duty)");
                }
            }

            summarySeconds += dt;
            if(summarySeconds >= SummarySeconds - StepSeconds / 2)
            {
                Report(now, $"boiler {boilerC:F2} C, heater {Percent(outputs[Heater].SummaryOnSeconds, summarySeconds)} %, " +
                    $"{pressureBar:F2} bar, pump {Percent(outputs[Pump].SummaryOnSeconds, summarySeconds)} %, " +
                    $"valve {Percent(outputs[Valve].SummaryOnSeconds, summarySeconds)} % open, " +
                    $"zero-cross {zeroCrossCount / summarySeconds:F0} Hz");
                foreach(var output in outputs)
                {
                    output.SummaryOnSeconds = 0;
                }
                zeroCrossCount = 0;
                summarySeconds = 0;
            }
        }

        private void Publish()
        {
            thermocouple.Temperature = boilerC;
            adc.Ain0 = TransducerZeroVolts + pressureBar * TransducerVoltsPerBar;
        }

        private void Report(TimeInterval now, string text)
        {
            this.Log(LogLevel.Info, "{0} t={1:F9}", text, now.TotalSeconds);
            if(!string.IsNullOrEmpty(TraceFile))
            {
                File.AppendAllText(TraceFile, $"[{now}] plant: {text}\n");
            }
        }

        private ulong HalfCycleMicroseconds()
        {
            return (ulong)Math.Round(1e6 / (2.0 * Math.Max(1, mainsHz)));
        }

        private static int Percent(double part, double whole)
        {
            return whole > 0 ? (int)Math.Round(100.0 * part / whole) : 0;
        }

        private TimeInterval Now => machine.ElapsedVirtualTime.TimeElapsed;

        private const int Heater = 0;
        private const int Pump = 1;
        private const int Valve = 2;
        private const int Alt = 3;

        private readonly IMachine machine;
        private readonly GaggiMax31855 thermocouple;
        private readonly GaggiAds1015 adc;
        private readonly Output[] outputs;
        private readonly LimitTimer stepTimer;
        private readonly LimitTimer zeroCrossTimer;
        private int mainsHz;
        private bool lineHigh;
        private bool heaterStuckOn;
        private double boilerC;
        private double pressureBar;
        private TimeInterval lastStep;
        private double summarySeconds;
        private int zeroCrossCount;
        private bool pumpRunning;
        private TimeInterval pumpRunStart;
        private TimeInterval pumpLastHigh;

        // One output: its level, and how long it was on since the last step and since the last summary.
        private class Output
        {
            public Output(string name, string onWord, string offWord)
            {
                Name = name;
                OnWord = onWord;
                OffWord = offWord;
            }

            // Adds the time on since the last account to the step's and the summary's totals.
            public void Account(TimeInterval now)
            {
                if(now > Since)
                {
                    if(On)
                    {
                        var seconds = (now - Since).TotalSeconds;
                        StepOnSeconds += seconds;
                        SummaryOnSeconds += seconds;
                        RunOnSeconds += seconds;
                    }
                    Since = now;
                }
            }

            // The time on since the last step, and starts the next.
            public double Take(TimeInterval now)
            {
                Account(now);
                var seconds = StepOnSeconds;
                StepOnSeconds = 0;
                return seconds;
            }

            public string Name { get; }
            public string OnWord { get; }
            public string OffWord { get; }
            public bool On { get; set; }
            public TimeInterval Since { get; set; }
            public double StepOnSeconds { get; set; }
            public double SummaryOnSeconds { get; set; }
            public double RunOnSeconds { get; set; }
        }
    }
}
