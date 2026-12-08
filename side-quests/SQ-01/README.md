# SQ-01 tools and recordings

Stage 0 of [SQ-01](../SQ-01-steam-refill-estimate.md) records a steam session with jug runs;
stage 1 fits the energy budget to it.

| File | What it is |
|---|---|
| `record_status.mjs` | Records the module's live status (`evt:status` over `ws://gaggimate.local/ws`, about 2 readings a second) to CSV. It only listens and sends nothing to the machine. Typed lines become timestamped notes, and after each jug run it says when the boiler has recovered. It also writes `<name>.settings.json` with the steam settings in force (a fixed list of keys, so the Wi-Fi passwords that `/api/settings` returns never reach the file). |
| `check_recording.mjs` | Stage 0 check: the timeline, one line per jug run, the refill after steam, the pump check, and pressure against the raw thermocouple with the wand closed. It ends with the stage 0 done-when. |
| `fit_budget.mjs` | Stage 1: fits heat loss and heat capacity to the idle readings and the heater power to the jug weights, predicts each run with the heater power fitted to the other runs, and estimates the water missing per steam session, with the pump corrected by the pump check. It ends with the stage 1 done-when. `--csv` writes the estimate for each reading to `<name>.fit.csv`, for plotting. |
| `pump-check-profile.json` | The pump check's brew profile (Q6): the pump at 0.4 ml/s with a 2 bar limit for 120 s, the same command the steam assist sends. Import it in the web UI. |
| `simulate_session.mjs` | Writes a made-up session that follows the run sheet, from a boiler model with known constants (and `<name>.truth.json` with them), to test the two tools above. |
| `test_fit.mjs` | Runs the fit on eleven simulated boilers and checks it finds what was simulated. |
| `recording.mjs`, `steam_table.mjs` | Shared code: reading a recording; water temperature from pressure and the heat to make steam (IAPWS-IF97 tables). |
| `YYYY-MM-DD-steam.csv` | Recordings, with their `.settings.json`. They hold sensor readings only. |

Needs Node 22 or later (the PC has v26). No packages to install. Run everything from the folder
that holds this branch: `C:\Users\petrv\pvyleta\gaggimate\.claude\worktrees\sq-01-steam-refill`
until it is merged.

## Run sheet

**Connect:** nothing to wire. The machine runs on mains as usual, so the ST-Link stays
unplugged (HANDOVER section 4, item 2). The PC only needs to be on the same Wi-Fi as the machine.

**Have to hand:** a kitchen scale (1 g steps), a jug of about 1 litre, a bowl or wide cup for
the pump check, about 3 litres of cold tap water, a towel. Fill the machine's water tank.

**Why two steam sessions:** the steam pump assist stops 10 minutes after it starts
(`STEAM_SAFETY_DURATION_MS`), and starts again only when steam mode is entered again. All the
runs take longer than that, so session A does the idle run and two jug runs, and session B does
the rest.

**Why fresh water for each run:** about 15 g of cold water is needed per gram of steam to keep
the jug below about 60 °C. Hotter water lets steam bubble through without condensing, and the
weight then reads low. 600 g covers a 60 s run; use 800 g for the 90 s run.

**Why wait after each run:** the fit adds up the heat from the moment the wand opens until the
boiler is back where it started, so the heat that went into the boiler's metal during the run is
counted too. The recorder says when that is.

**Why the pump check:** during steam the pump puts water back at 0.4 ml/s, a few per cent of
its power, where a vibration pump may give less than its model says (risk R3). The jug runs
cannot show that, and it changes how much water the fit says is missing. The check runs the
pump the same way with the brew valve open, so what it pumps comes out of the group and can be
weighed. It goes first, before any steaming, while the boiler is full: then every gram pumped in
pushes a gram out.

### Start

1. Machine on in brew mode and warm (15 minutes or more).
2. In PowerShell, in the folder above, start the recorder and leave the window in front:

   ```powershell
   node side-quests/SQ-01/record_status.mjs "side-quests/SQ-01/$(Get-Date -Format yyyy-MM-dd)-steam.csv"
   ```

   Every 5 s it prints a line like `10:12:18  steam  ct 151.2  pr 4.10 bar  ... assist on`.
   While it runs, type a letter and press Enter to note the time:

   | Type | Means |
   |---|---|
   | `o` | wand fully open |
   | `h` | wand partly open |
   | `c` | wand closed |
   | `g 31` | the jug gained 31 g |
   | `p 46` | pump check: the bowl gained 46 g |

   Type `o` just before opening the knob and `c` just after closing it. A second either way is
   fine. After `c` the recorder prints `waiting for the pressure to come back`, then
   `pressure back ...; wait 30 s more`, then **`ready for the next step`**.

### Pump check

3. In the web UI (`http://gaggimate.local`), open Profiles, choose **Import profiles** and pick
   `side-quests/SQ-01/pump-check-profile.json` from the folder above. It shows up as
   **[Utility] SQ-01 pump check**. Select it. (Utility profiles are not saved to the shot
   history.)
4. Take the portafilter out. Put the bowl on the scale under the group, wide enough to catch
   drips from the whole shower screen, and tare it.
5. Start a brew the way you usually do. The pump runs slowly for 2 minutes, so the water only
   dribbles out, then it stops by itself. Turn the brew switch back off if it is a latching one.
   If the web UI asks you to confirm a warning, confirm it.
6. Wait 10 s for the last drips, weigh the bowl, and type `p` and the weight, for example
   `p 46`. About 48 g means the pump gives what its model says. Then **select your usual
   profile again**.

### Session A

7. Flip the steam switch on. Keep the wand closed. When the recorder's line says `assist on`,
   note the time. Session A takes about 9 of the assist's 10 minutes. If the line says
   `assist off` before step 11 is over, finish the step and go on to step 12: the data is still
   good.
8. **Idle run.** Leave the wand closed for 4 minutes.
9. **Jug run, 30 s.** Put the jug with 600 g of cold water on the scale and tare it. Hold the
   wand tip about 2 cm under the water. Type `o`, open the knob fully, keep it open for 30 s, close
   it, type `c`, and lift the wand out straight away. Put the jug back on the scale and type
   `g` and the weight it shows, for example `g 17`.
10. Wait for `ready for the next step` (about 1.5 minutes).
11. **Jug run, 60 s**, as in step 9, with fresh water. Wait for `ready for the next step`.
12. Flip the steam switch off. The machine goes back to brew mode and refills for `steamFillTime`
    (1 s). Wait 30 s.

### Session B

13. Flip the steam switch on again and wait for `assist on`.
14. **Jug run, 90 s**, as in step 9, with 800 g of fresh water. Wait for `ready for the next step`.
15. **Partly open run, 60 s.** Same as step 9, but open the knob about a quarter of the way and
    type `h` instead of `o`. Wait for `ready for the next step`.
16. Flip the steam switch off and let the recorder run for 30 s more. Stop it with Ctrl+C.

### Check (stage 0)

```powershell
node side-quests/SQ-01/check_recording.mjs "side-quests/SQ-01/$(Get-Date -Format yyyy-MM-dd)-steam.csv"
```

Stage 0 is done when both lines at the end say `PASS`: at least three fully open jug runs with
a weight, and pressure that follows the temperature with the wand closed. The pump check is
listed above them, with the share of its model the pump gave. If a note was missed, it can be
added afterwards as a line in the CSV with the time and the note in the last column, or told to
the agent.

## Fit (stage 1)

```powershell
node side-quests/SQ-01/fit_budget.mjs "side-quests/SQ-01/$(Get-Date -Format yyyy-MM-dd)-steam.csv"
```

Options: `--watts` the nameplate wattage if known (only a starting value: the jug runs set the
heater power), `--room` the room temperature in °C (default 20), `--pump-scale` to override
the pump check, `--csv` the per-reading estimate for plotting. Stage 1 is done when the last
line says `PASS`: every fully open run within 15 % of its weight, each predicted with the heater
power fitted to the other runs.

To test the fit itself: `node side-quests/SQ-01/test_fit.mjs` (about a minute).
