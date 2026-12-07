# SQ-01 tools and recordings

Stage 0 of [SQ-01](../SQ-01-steam-refill-estimate.md): record a steam session with jug runs.

| File | What it is |
|---|---|
| `record_status.mjs` | Records the module's live status (`evt:status` over `ws://gaggimate.local/ws`, about 2 readings a second) to CSV. It only listens and sends nothing to the machine. Typed lines become timestamped notes. It also writes `<name>.settings.json` with the steam settings in force (a fixed list of keys, so the Wi-Fi passwords that `/api/settings` returns never reach the file). |
| `check_recording.mjs` | Reads a recording and prints the timeline, one line per jug run, the refill after steam, and pressure against the raw thermocouple with the wand closed. It ends with the stage 0 done-when checks. |
| `steam_table.mjs` | Water temperature from gauge pressure (IAPWS-IF97 saturation table). |
| `YYYY-MM-DD-steam.csv` | Recordings, with their `.settings.json`. They hold sensor readings only. |

Needs Node 22 or later (the PC has v26). No packages to install.

## Run sheet

**Connect:** nothing to wire. The machine runs on mains as usual, so the ST-Link stays
unplugged (HANDOVER section 4, item 2). The PC only needs to be on the same Wi-Fi as the machine.

**Have to hand:** a kitchen scale (1 g steps), a jug of about 1 litre, about 3 litres of cold
tap water, a towel. Fill the machine's water tank.

**Why two steam sessions:** the steam pump assist stops 10 minutes after it starts
(`STEAM_SAFETY_DURATION_MS`), and starts again only when steam mode is entered again. All the
runs take longer than that, so session A does the idle run and two jug runs, and session B does
the rest.

**Why fresh water for each run:** about 15 g of cold water is needed per gram of steam to keep
the jug below about 60 °C. Hotter water lets steam bubble through without condensing, and the
weight then reads low. 600 g covers a 60 s run; use 800 g for the 90 s run.

### Start

1. Machine on in brew mode and warm (15 minutes or more).
2. In PowerShell at the repo root, start the recorder and leave the window in front:

   ```powershell
   node side-quests/SQ-01/record_status.mjs side-quests/SQ-01/2026-12-07-steam.csv
   ```

   Every 5 s it prints a line like `10:12:18  steam  ct 151.2  pr 4.10 bar  ... assist on`.
   While it runs, type a letter and press Enter to note the time:

   | Type | Means |
   |---|---|
   | `o` | wand fully open |
   | `h` | wand partly open |
   | `c` | wand closed |
   | `g 31` | the jug gained 31 g |

   Type `o` just before opening the knob and `c` just after closing it. A second either way is
   fine.

### Session A

3. Flip the steam switch on. Keep the wand closed. When the recorder's line says `assist on`,
   note the time: **everything in session A has to finish within 10 minutes of that.**
4. **Idle run.** Leave the wand closed for 5 minutes.
5. **Jug run, 30 s.** Put the jug with 600 g of cold water on the scale and tare it. Hold the
   wand tip about 2 cm under the water. Type `o`, open the knob fully, keep it open for 30 s, close
   it, type `c`, and lift the wand out straight away. Put the jug back on the scale and type
   `g` and the weight it shows, for example `g 17`.
6. Wait until the pressure in the recorder's line is back where it was before the run, about a
   minute.
7. **Jug run, 60 s**, as in step 5, with fresh water.
8. Flip the steam switch off. The machine goes back to brew mode and refills for `steamFillTime`
   (1 s). Wait 30 s.

### Session B

9. Flip the steam switch on again and wait for `assist on`.
10. **Jug run, 90 s**, as in step 5, with 800 g of fresh water. Wait for the pressure to recover.
11. **Partly open run, 60 s.** Same as step 5, but open the knob about a quarter of the way and
    type `h` instead of `o`.
12. Flip the steam switch off and let the recorder run for 30 s more. Stop it with Ctrl+C.

### Check

```powershell
node side-quests/SQ-01/check_recording.mjs side-quests/SQ-01/2026-12-07-steam.csv
```

Stage 0 is done when both lines at the end say `PASS`: at least three fully open jug runs with
a weight, and pressure that follows the temperature with the wand closed. If a note was
missed, it can be added afterwards as a line in the CSV with the time and the note in the last
column, or told to the agent.
