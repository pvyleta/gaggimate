# SQ-01: Steam refill from an energy budget

| | |
|---|---|
| Status | parked |
| Opened | 2026-12-07 |
| Owner at the machine | stages 0 and 3 |
| Touches | stage 0 and 1: tools only. Stages 2 and 3: display firmware (`display-headless-n16r8`), behind a build flag |

## 1. The question

While steaming, the boiler loses water as steam. The steam pump assist puts some back, but at
a fixed rate whenever pressure is low. Can the firmware **estimate how much water has left the
boiler** from the sensors it already has, and refill to match?

The owner's idea: cross-check the boiler temperature against the pressure. The owner's
impression of Gaggiuino is that it fills continuously while steam is released, at a rate that
follows how much steam goes out.

## 2. What we know (2026-12-07)

### 2.1 How the steam assist works today: VERIFIED (code)

- **Start.** The steam switch puts the display in steam mode (`Controller.cpp:1794-1813`). The
  assist starts by itself once the boiler is within 5 °C of the steam target: `loopLogic`
  calls `activate()` (`Controller.cpp:679-682`). It runs for at most 10 minutes
  (`STEAM_SAFETY_DURATION_MS`, `constants.h:8`). It starts once per entry into steam mode:
  every mode change clears `steamReady` (`Controller.cpp:1429`), and once the 10 minutes are up
  the steam process ends (`SteamProcess.h`, `isActive()`) and does not start again until steam
  mode is left and entered again. Flipping the steam switch off goes to brew mode
  (`Controller.cpp:1808-1810`).
- **Pump command.** On boards with a pressure sensor the display sends flow mode with a target
  flow of `steamPumpPercentage` × 0.1 ml/s and a pressure limit of `steamPumpCutoff`, with the
  brew valve closed (`Controller.cpp:1114-1121`). The controller takes the lower of the duty
  that holds the flow and the duty that holds the pressure limit
  (`PressureController.cpp:69-76`). So the pump runs at the set flow below the cutoff and
  fades out as pressure reaches it.
- **After steaming.** When steam mode is left for brew or hot water, the pump runs at full power
  for `steamFillTime` (`BoilerFillPlugin.cpp:12-16`; stored in ms, shown in seconds in the web
  UI). This is a fixed amount, not sized to what was lost.
- **Steam sessions are not logged.** Shot history records brews only.
- **Reported values during steam.** The temperature in the status stream has the temperature
  offset taken off (`Controller.cpp:1437`). Pressure is passed through unchanged; the pressure
  offset only applies during a brew (`Controller.cpp:1445-1446`).

### 2.2 The owner's settings: VERIFIED (read from `/api/settings` on 2026-12-07)

| Setting | Value | Meaning |
|---|---|---|
| `steamPumpPercentage` | 4 | 0.4 ml/s while below the cutoff |
| `steamPumpCutoff` | 2 | 2 bar |
| `targetSteamTemp` | 155 | °C, offset-corrected |
| `temperatureOffset` | 8 | the controller holds the raw thermocouple at 163 °C for steam |
| `boilerFillActive`, `steamFillTime` | true, 1 s | full-power refill after leaving steam |
| `pumpModelCoeffs` | 10.205, 5.521 | pump flow model: ml/s at 1 bar and at 9 bar |
| Machine profile | `gaggia-classic` | GaggiMate's "Gaggia Classic (1991–2014)"; single boiler, pressure sensor, no hardware scale |
| `pid` | 58.397, 1.027, 249.055, 0 | the profile's default; the fourth value (heater feedforward from wattage) is 0, so no autotune with a wattage has run |

### 2.3 What Gaggiuino does: VERIFIED (source)

Read on 2026-12-07 from `Zer0-bit/gaggiuino` at branch `release/stm32-blackpill`:
`src/functional/just_do_coffee.cpp:78-110` (`steamCtrl`) and `just_do_coffee.h:15-17`.

- Below 2 bar (`activeSteamPressure_`) the pump runs at raw value 3 out of `PUMP_RANGE` 100,
  that is 3 of every 100 possible pump strokes. At or above 2 bar the pump is off.
- Heater and pump go off above 11 bar (`steamThreshold_`) or above the steam setpoint.
- **There is no estimate of the water lost.** The rate only seems to follow the steam released
  because the pump switches with pressure: the more steam goes out, the longer pressure stays
  under 2 bar, so the longer the pump runs.
- DERIVED: at 50 Hz, 3 % is about 1.5 pump strokes per second. At Gaggiuino's 0.27 ml per
  stroke at 0 bar (`src/peripherals/pump.cpp:10`) that is about 0.4 ml/s. So GaggiMate's
  defaults (0.4 ml/s, 2 bar) already match Gaggiuino.

### 2.4 Data available without a firmware change: VERIFIED (code)

The module's websocket (`ws://gaggimate.local/ws`) sends `evt:status` every 500 ms
(`WebSocketHandler.h:11`) with these fields (`WebSocketHandler.cpp:485-498`):

| Field | Meaning |
|---|---|
| `ct` | boiler temperature, °C, offset removed (add 8 for the raw thermocouple) |
| `tt` | target temperature |
| `pr` | pressure, bar |
| `fl` | pump flow from the controller's pump model, ml/s |
| `pw` | pump power, % |
| `hp` | heater duty, % (`Heater::getDutyCycle()`, `Heater.h:33`; sent at `GaggiMateController.cpp:635`) |
| `process.a` | 1 while the current process runs; in steam mode, 1 while the pump assist runs (`WebSocketHandler.cpp`, `publishTelemetry`) |

The mode is in the slower part of the same message (`m`), sent when it changes and at least
every 10 s. This is enough to record a steam session from a PC on the same network:
`SQ-01/record_status.mjs` does it (2026-12-07, run against the machine in standby: a reading
about every 500 ms, as expected).

## 3. The idea

### 3.1 In plain language

Every gram of steam takes about 2.2 kJ of heat to make. That heat comes from two places: the
heater, and heat stored in the boiler water and metal, which comes out as steam when the
pressure drops. If we know how much heat went in and how much the boiler cooled, we know how
much steam left, and so how much water has to go back.

The water temperature comes from the pressure, not the thermocouple. In a boiler that holds
both water and steam, the pressure fixes the water temperature. The pressure sensor responds
at once. The thermocouple sits on the outside of the boiler and lags.

### 3.2 The budget

```
Tw         = T_sat(pr)                          water temperature from pressure, °C
steam_out  = ( W_heater * hp/100
             - Q_loss
             - C * dTw/dt
             - pump_in * 4.18 * (Tw - T_in) )
             / h_fg(Tw)                         steam leaving, g/s
deficit    = integral of (steam_out - pump_in)  water missing, g
```

| Symbol | Meaning | Where it comes from |
|---|---|---|
| `W_heater` | heater power at full duty, W | nameplate (Q1), corrected for mains voltage (Q4) |
| `Q_loss` | heat lost to the room at steam temperature, W | stage 0 idle run: with the wand closed and pressure steady, `steam_out` is 0, so `Q_loss = W_heater * hp/100` |
| `C` | heat capacity of the boiler water and metal, J/K | stage 0 idle run: while the boiler heats with the wand closed, `C = (W_heater * hp/100 - Q_loss) / (dTw/dt)` |
| `pump_in` | water pumped in, g/s | `fl`, the controller's pump model (risk R3) |
| `T_in` | temperature of the water drawn from the tank, °C | room temperature |
| `h_fg` | heat needed to turn 1 g of boiling water into steam, J/g | steam tables, see 3.3 |

The idle runs only give `C` and `Q_loss` relative to `W_heater`. The jug test in stage 0 fixes
the absolute scale, because it weighs the steam directly.

### 3.3 Numbers to expect: DERIVED (steam tables, gauge pressure)

| Pressure (bar) | Water temperature (°C) | Heat to make 1 g of steam (J) |
|---|---|---|
| 0.5 | 112 | 2,226 |
| 1 | 120 | 2,202 |
| 1.5 | 128 | 2,182 |
| 2 | 134 | 2,164 |
| 3 | 144 | 2,133 |
| 4 | 152 | 2,108 |

- A 1.3 kW heater at full duty, with no losses, makes about 0.6 g of steam per second. If the
  pump puts the same amount back, heating that cold water to boiling takes about 0.48 kJ per
  gram (22 % on top), and the rate drops to about 0.5 g/s.
- A minute of hard steaming uses about 30 g. Q2 asks what the boiler holds.
- Each 1 bar drop in pressure (about 14 °C of water temperature) turns about 3 g of every
  100 g of water into steam, plus more from the heat in the metal.
- Water at 155 °C under its own steam would sit at about 4.4 bar. The 155 °C target is held at
  the thermocouple, so the water will be somewhat cooler, but it should still sit above 2 bar
  with the wand closed. If so, the pump only runs while steam leaves faster than the heater
  makes it. UNVERIFIED until stage 0.

### 3.4 The owner's temperature-against-pressure check, as a low-water alarm

The owner's idea does a different job well. Compare the raw thermocouple (`ct + 8`) with
`T_sat(pr)`. With a full boiler, the metal near the thermocouple sits a fairly steady margin
above the water temperature. That margin depends on the heater duty. As the water level drops
and the element runs drier, the metal heats faster than the water, so the gap grows.

This needs a baseline measured with a full boiler at each heater duty. It depends on where the
thermocouple is mounted (Q3). UNVERIFIED on this machine.

### 3.5 What the estimate would then drive

1. **During steam.** Set the pump flow to the estimated `steam_out` plus a small correction
   for the deficit, instead of a fixed 0.4 ml/s. Keep `steamPumpCutoff` as a hard ceiling.
2. **After steam.** Size the refill to the deficit instead of a fixed 1 s at full power.
3. **Optional.** Warn when the deficit, or the gap in 3.4, says the boiler is running low.

## 4. Stages

### Stage 0: Record a steam session (no firmware change)

- **Needs:** the owner at the machine; a kitchen scale; a jug of about 1 litre and about
  3 litres of cold water (fresh water for every run, see below); a bowl for the pump check;
  this PC on the same network.
  The tools are ready in `side-quests/SQ-01/` (2026-12-07): `record_status.mjs` writes every
  `evt:status` reading to CSV with typed notes for the wand and the weights, and
  `check_recording.mjs` checks a recording against the done-when below. The step-by-step run
  sheet is [SQ-01/README.md](SQ-01/README.md). Since 2026-12-08 the recorder also says when
  the boiler has recovered after each run.
- **Do** (in two steam sessions, because the assist stops 10 minutes after it starts, see 2.1):
  0. **Pump check** (Q6, added 2026-12-08), first, in brew mode, while the boiler is full:
     the profile `SQ-01/pump-check-profile.json` (imported in the web UI) runs the pump at
     0.4 ml/s with a 2 bar limit for 120 s, the command the steam assist sends
     (`Controller.cpp:1114-1121`), but with the brew valve open and no portafilter. With the
     boiler full, every gram pumped in pushes a gram out of the group into a bowl on the
     scale. About 48 g if the pump model is right; 120 s rather than 60 s so the scale's 1 g
     steps cost 2 % rather than 4 %. The profile validates against `schema/profile.json`; as
     a utility profile it is not saved to the shot history (`ShotHistoryPlugin.cpp:351`).
  1. **Idle run** (session A). Start recording with the machine in brew mode and warm. Flip
     the steam switch, wait until the assist starts, then keep the wand closed for 4 minutes
     (5 first planned; 4 leaves room in the assist's 10 minutes for the waits below). This
     gives `Q_loss` and `C`.
  2. **Jug runs.** For each run, fresh cold water in the jug, tared on the scale. Steam into it
     with the wand fully open, close, weigh, then wait until the pressure is back where it was
     before the run, plus 30 s: stage 1 sums each run until the boiler has recovered (see
     stage 1). Session A: 30 s, recover, 60 s, recover; flip the switch off (this records the
     refill after steam), then on again for session B: 90 s, recover. The weight
     gained is the steam that left the boiler. DERIVED: condensing 1 g of steam and warming
     it to 60 °C gives off about 2.47 kJ, enough to warm about 13 g of water from 15 °C to
     60 °C. So 600 g covers a 60 s run at about 0.6 g/s and 800 g the 90 s run. The 300 g in
     one jug for all runs first planned here would have come near boiling, letting steam
     escape uncondensed.
  3. **One partly open run** of 60 s (session B), to see how the estimate does when the
     opening is unknown.
  4. Flip the steam switch off and record for 30 s more, to catch the refill after steam.
- **Done when:** the CSV and the weights for at least three jug runs are in
  `side-quests/SQ-01/`, and the recording shows pressure following the steam temperature
  with the wand closed. That shows the sensor sees boiler pressure (R5). `check_recording.mjs`
  prints `PASS` for both.

### Stage 1: Fit the budget offline

- **Needs:** stage 0; answers to Q1 and Q4 if possible.
- **Do:** compute `Tw`, fit `Q_loss` and `C` from the idle run, then run the budget over the
  jug runs and compare `steam_out` summed over each run with the weight gained. Also plot the
  gap from 3.4.
- **Done when:** the estimate is within ±15 % of the jug weight on every fully open run, or
  this file records why it cannot be, and the quest is set to `dropped` or `parked`.
- **Tools (ready 2026-12-08, not yet run on a real recording):** `SQ-01/fit_budget.mjs` does
  the steps above and prints the done-when. Choices made while testing it on simulated
  sessions:
  1. **Each run is summed from the opening until the boiler has recovered** (water
     temperature back within 0.3 °C of its value before the run, plus 20 s), not only until
     the closing. While the wand is open the heater runs flat out and the metal runs ahead of
     the water; the heat held in the metal only reaches the water later. Summed to the closing
     only, the estimate read 13 to 23 % high on the first simulated session; summed to
     recovery, the fully open runs came within 3 % of their weights. A live estimator in stage 2 sees the same: its running total settles once
     the boiler has recovered.
  2. **The heater power `W` is fitted to the jug weights**, and each run is predicted with
     `W` fitted to the other runs only (leave one out), so no run checks itself. The idle
     readings only give `Q_loss` and `C` relative to `W` (3.2).
  3. **`Q_loss` comes from the steady idle windows, `C` from the windows where `Tw` moves.**
     Fitted together, the heat-up pulled the loss low, and the estimate then read 0.9 g of
     steam a minute with the wand closed, about 4 g over a session.
  4. **The per-session sum starts when the steam process starts** (or the wand first opens),
     not on entering steam mode. During the heat-up before it nothing leaves, and the
     one-store budget would read the heat going into the metal ahead of the water as steam.
  5. **The pump check corrects the pump's water in steam mode only.** It measures the pump
     at the assist's low power; the 1 s full-power refill after steam keeps the model's
     figure, sized as the model's flow during the pulse times `steamFillTime`. Summing the
     readings instead catches the 1 s pulse as 2 or 3 readings and is off by up to 25 %.
- **Tested (DERIVED, simulation only):** `SQ-01/simulate_session.mjs` follows the run sheet on
  a boiler model with two heat stores (metal and water) where the fit assumes one, and
  `SQ-01/test_fit.mjs` runs eleven such boilers (heater 1100 to 1450 W, heavier metal,
  slower metal-to-water heat flow, more loss, a smaller boiler, a pump that gives 70 % of its
  model with and without the pump check). All eleven pass: `W` within 4 % (7 % with the weak
  pump and no check), every fully open run within 6 % of its true steam with `W` left out,
  steam per session within 5 %, and the water missing per session within 5 g wherever the
  session has a pump check. Without it, the weak pump's missing water read 7 g low (R3). The
  simulation's constants are guesses, so this shows the fit works on a boiler of the right
  kind, not that it will on this one.

### Stage 2: Estimator in the firmware, report only

- **Needs:** stage 1 passed; a T-card in TASKS.md.
- **Do:** compute `steam_out` and `deficit` in the display firmware behind a new build flag,
  with the stage 1 constants. Add the deficit to `evt:status` as a new field. The web UI does
  not show it (no web UI changes), but the stage 0 script records it. Leave the pump
  behaviour unchanged.
- **Done when:** a repeat of the stage 0 jug runs shows the live deficit within the stage 1
  tolerance, and the three builds in the TASKS protocol still pass with stock `controller`
  sizes unchanged.

### Stage 3: Let the estimate drive the refill

- **Needs:** stage 2; the owner at the machine.
- **Do:** drive the pump flow from the estimate during steam and size the post-steam refill
  to the deficit, both behind the same build flag. Keep the cutoff as a ceiling and cap the
  water added per session (R1).
- **Done when:** a 2-minute steaming run holds pressure at least as well as today, no water
  spits from the wand, the boiler is back to its starting level after the refill (judged by
  the next steam run's idle behaviour), and the gap from 3.4 never grows past its full-boiler
  baseline.

## 5. Risks and limits

- **R1. Overfilling.** Too much water gives wet steam or water out of the wand, and a long
  wait to get back to steam pressure. Keep the pressure cutoff as a hard ceiling and cap the
  total refill per session.
- **R2. Underfilling.** Too little water lets the element run dry, which can trip the
  thermostat or thermal fuse. The thermal-runaway shutoff stays as it is (PLAN section 3).
- **R3. The pump model at low power is not calibrated on this machine.** At 0.4 ml/s the pump
  runs at a few percent duty, where a vibration pump may deliver less than the model says.
  The 2026-12-07 08:19 shot ran capped at 2 ml/s and built only 2 bar. That alone does not
  show the model is wrong, because it could also come from the grind. UNVERIFIED.
  DERIVED (simulation, 2026-12-08): the jug runs cannot show this. With a pump that gives 70 %
  of its model, the fit still passed, but `W` came out 8 % high and the water missing per
  session 7 g low (of about 40 g). The pump check (Q6, stage 0 step 0) measures it; with the
  check in the simulated session, the missing water came within 4 g.
- **R4. Heater power follows the square of the mains voltage.** A 5 % voltage sag gives about
  10 % less heat, which goes straight into the estimate.
- **R5. The pressure sensor must see boiler pressure** while the brew valve is closed. Today's
  assist already relies on this. Stage 0 checks it.
- **R6. The 10-minute steam limit, the thermal-runaway shutoff and the link-loss stop stay as
  they are.** Firmware changes stay behind a build flag (PLAN section 3).

## 6. Open questions

- **Q1.** What heater wattage is on the machine's nameplate? (owner) Not needed for stage 0:
  the jug runs set the scale. VERIFIED (code, 2026-12-07): GaggiMate's machine profiles carry
  no wattage; `gaggia-classic.json` and `gaggia-classic-pro.json` set only `pid` and
  `temperatureOffset`, and they are identical. The only wattage in GaggiMate is the PID
  autotune input (`CalibrationTab.jsx:20`, default 1360 W, hint "Gaggia Classic: 1360 W"),
  used once to set the feedforward gain to 1000 / W and not stored as a wattage. Lead,
  UNVERIFIED: 1360 W fits the profile chosen (the 1991 to 2014 Classic) and a replacement
  element listing of 680 W at 230 V, if the boiler has two; Gaggia's spec for the later
  Classic Pro gives 1200 W at 230 V. Stage 1 can start from 1360 W.
- **Q2.** How much water does the boiler hold? This depends on which Classic it is. (owner,
  then a source)
- **Q3.** Where is the thermocouple mounted on the boiler? (owner, or the install photos)
  Lead, UNVERIFIED (search results, pages not read in full): the GaggiMate install guides for
  the Classic and the Classic Pro put the M4 thermocouple in the threaded hole of the brew
  thermostat on top of the boiler (<https://docs.gaggimate.eu/docs/installation-gcp>,
  <https://docs.gaggimate.eu/docs/installation-gc>). Gaggiuino's install is the same kind of
  M4 sensor; a forum post says some later boilers clamp the thermostats instead of screwing
  them in.
- **Q4.** What is the usual mains voltage at the machine? (owner, from a meter or a smart
  plug, if one is to hand)
- **Q5.** With today's 0.4 ml/s and 2 bar, does a long steaming session run out of steam
  pressure, or does the boiler come back noticeably low? (owner)
- **Q6.** Does the pump deliver 0.4 ml/s when its model says so (R3)? In the run sheet since
  2026-12-08 as stage 0 step 0: the pump-check profile for 120 s with no portafilter, into a
  bowl on the scale; about 48 g if the model is right. `fit_budget.mjs` uses the result. It
  checks the pump at about 0 bar, where the assist works against 1 to 2 bar; the pump model
  allows for back pressure, so the two should agree if its low-power end is right.
  (owner, at the machine)

## 7. Log

- 2026-12-07: Opened from a question in a session. The facts in section 2 come from the code,
  the machine's own API and Gaggiuino's source on that day. Nothing has run yet.
- 2026-12-07: Stage 0 prepared (branch `sq-01-steam-refill`). Added `SQ-01/record_status.mjs`,
  `check_recording.mjs`, `steam_table.mjs` and the run sheet `SQ-01/README.md`. The recorder ran
  against the machine in standby for 15 s (24 readings, notes written, no secrets in the
  settings file); the check ran on that recording and on a synthetic steam session. Stage 0
  changed in two ways: two steam sessions, because the assist stops after 10 minutes, and
  fresh water for each jug run. Next: the owner records the session.
- 2026-12-08: Stage 1 tools written ahead of the recording, at the owner's request (branch
  `sq-01-steam-refill`, still separate): `SQ-01/fit_budget.mjs`, the simulator
  `simulate_session.mjs`, the test `test_fit.mjs`, and `recording.mjs` (shared with
  `check_recording.mjs`, whose output did not change). The fit passes on ten simulated
  boilers; the choices and results are under stage 1. The recorder now says when the boiler
  has recovered after a run (tested against a fake module replaying a simulated run). The run
  sheet changed: a 4-minute idle run and a wait for recovery after every run. Added Q6. Next:
  still the owner's recording (stage 0); then run `fit_budget.mjs` on it.
- 2026-12-08: The owner asked for the pump check (Q6) in the run sheet. Added
  `SQ-01/pump-check-profile.json` (validated against `schema/profile.json`) as stage 0 step 0,
  the recorder's `p` note, a pump check section in `check_recording.mjs`, and the measured
  pump share in `fit_budget.mjs` (steam-mode flows only); the refill after steam is now sized
  from `steamFillTime`. Simulator and test cover it: eleven cases pass.
- 2026-12-09: parked by the owner. The owner started the stage 0 recording at 18:39 and it ran for two hours with no steam
  and no jug run (the machine stayed in Brew and Standby, and the recorder lost its link eight times), so stage 0 is
  still not done. The recording is not kept in the repo. The handover for picking this up again is
  `docs/fork/side-quests/SQ-01/HANDOVER.md` on `master`.
