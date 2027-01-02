# Test bench

Upstream's own firmware on two boards, without a machine:

| Board | Firmware | Link |
|---|---|---|
| Waveshare ESP32-S3-Zero **N8R8** | upstream's `controller`, with a simulated machine in place of its pins | Bluetooth |
| ESP32-S3 N16R8 module | upstream's `display-headless`, unchanged | Bluetooth, Wi-Fi |

Nothing is wired between them; each needs USB only. `bench.py` puts this folder over a separate checkout of upstream
(`gm-testbench`, next to this repository), at any commit or pull request. No file of upstream's is edited.

## Steps

```bash
export PYTHONUTF8=1
B="python fork/testbench/bench.py"
$B build                                   # upstream's master; --ref <branch|tag|commit>, --pr 1128
$B ports                                   # which COM port is which
$B flash --controller COM5 --display COM3
$B prepare --host <the module's address>   # once: name, pressure sensor, pump and PID as on the owner's machine
$B run --controller COM5 --display COM3    # every scenario but descale (17 min)
$B run --controller COM5 coffee steam --log "$TEMP/controller.log"
$B do --controller COM5 "temp 93" "knob 1"
```

`bench.py` sends nothing to a display whose controller is not a bench build, so it cannot start the real machine.
To pair the Zero with another module: `do --controller COM5 "restart pair"`.

## Scenarios

| Name | Passes when |
|---|---|
| `link` | the display shows the temperature and pressure the sensors read |
| `coffee` | the 9 bar profile runs to its end at 8 to 10.5 bar, and the shot is saved |
| `steam` | it heats up, steams for 40 s and stays under 170 °C |
| `water` | 20 s of hot water come out of the wand |
| `flush`, `backflush` | the profile runs to its end; the blind basket reaches 8 bar five times |
| `descale` | the whole profile runs to its end |
| `probe-fault` | the heater stops within 4 s of a loose thermocouple, and the display shows it |
| `overheat` | the outputs stop at 170 °C with a welded heater relay |
| `restart` | the display finds the controller again |
| `lost-link` | the heater stops 18 to 23 s after the display goes silent |

## Commands of the simulated machine

`do`, or a line with `!` in front on the Zero's USB port:

| Command | Effect |
|---|---|
| `knob 0..1` | steam and water wand |
| `basket none`, `coffee`, `blind` | what is in the group |
| `grind 1` | resistance of the coffee; 1 is the recorded one |
| `temp 93` | the boiler's temperature, now |
| `brew on`, `steam on` | the machine's switches |
| `tank off`, `mains off`, `adc off` | empty tank, no mains, no pressure sensor |
| `probe open`, `silent`, `ok` | thermocouple loose, not answering, fine |
| `stuck on` | heater relay welded |
| `range 16` | pressure sensor's range in bar; the display's Pressure Scaling has to match |
| `report 200` | a line of readings every 200 ms, 0 for none |
| `restart on`, `restart pair` | restart the controller; `pair` opens its pairing window |

## How it works

The linker's `--wrap` sends the controller's calls of `digitalRead()`, `digitalWrite()`, `analogReadMilliVolts()`,
`i2cRead()` and `i2cWrite()` to [`Testbench.cpp`](lib/gm_testbench/src/Testbench.cpp). That answers as the MAX31855 and the
ADS1115 do, bit by bit and register by register, so upstream's sensor drivers run too. The zero-cross signal is real: the
chip's PWM drives pin 21 at 100 Hz and the controller's interrupt fires on it. The board is the GaggiMate Pro Rev 1.1.

[`Plant.h`](lib/gm_testbench/src/Plant.h) is the machine: boiler, water, pump, group and wand. Its constants are fitted to
recordings from the owner's machine, and `test/fork/test_testbench_plant` holds it to them: a shot of 2026-12-31 and a
steaming of 2026-12-30.

Not covered: the real sensors, pins, relays and electrical noise, a hardware scale, the dual boiler, and a display with a
screen.
