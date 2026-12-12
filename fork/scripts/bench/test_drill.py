"""Host tests for drill.py: the whole drill against a small model of the machine, the monitors, the log and shot scans.

Run: python -m unittest discover -s fork/scripts/bench -p "test_drill.py"
No machine needed. The model (FakeClassic) is crude physics, enough for every step's conditions to come true or not.
"""
import io
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import drill  # noqa: E402
import gm  # noqa: E402


class FakeClassic:
    """A Classic in a few lines: the drill's hands flip its rockers, and each next_status() moves the clock and the
    readings on by `timeout` seconds."""

    def __init__(self, mode="standby", temp=40.0):
        self.t = 0.0
        self.mode = mode
        self.temp = temp
        self.pressure = 0.0
        self.flow = 0.0
        self.pump = 0.0
        self.heater = 0.0
        self.active = False
        self.portafilter = None  # None or "blind"
        self.knob = False
        self.steam_valve = False
        self.residual = None  # pressure the boiler holds when a shot starts, from the last one
        self.fill_pressure = 5.0  # what it falls to while the valve fills the empty group
        self.fill_until = 0.0
        self.coast_until = 0.0  # the boiler still rises this long after the knob opens, as on the machine
        self.error = 0
        self.ticks = 0
        self.shot_started = None
        self.shot_ids = [100, 101]
        self.samples = {}
        self.deleted = []
        self.log_text = ["[1000][I][boot] reset=por,bor,pin csr=0x0e000000", "[1001][I][boot] stop=none",
                         "[1002][W][GaggiMateController] Heater rise check is off in this build (T-95)"]
        # Changes to the model: rockers that do nothing, a frozen pressure, an error at a given time.
        self.dead_brew_rocker = False
        self.frozen_pressure = None
        self.error_at = None
        self.keys = []
        self.shots_fail = 0  # the next this many shots() calls fail
        self.log_page = None  # lines per log answer, as the module's 16 KB limit would page a full ring

    # The drill's hands.
    def hands(self, action):
        if action == "brew_on_off" and self.mode == "standby":
            self.mode = "brew"
        elif action == "brew_on" and not self.dead_brew_rocker:
            if self.mode == "standby":
                self.mode = "brew"
            elif not self.active:
                self.active = True
                self.shot_started = self.t
                if self.residual is not None:
                    self.pressure = self.residual
                    self.fill_until = self.t + 1.0
                self.current = []
        elif action == "brew_off" and self.active:
            self._end_shot()
        elif action == "steam_on":
            self.mode = "steam"
        elif action == "steam_off":
            self.mode = "brew"
        elif action == "blind_in":
            self.portafilter = "blind"
        elif action == "portafilter_out":
            self.portafilter = None
        elif action == "knob_open":
            self.knob = True
        elif action == "knob_close":
            self.knob = False
        elif action == "steam_open":
            self.steam_valve = True
        elif action == "steam_close":
            self.steam_valve = False
        elif action == "web_brew":
            self.mode = "brew"
        return None

    def _end_shot(self):
        self.active = False
        if self.t - self.shot_started > 7.5:
            shot_id = self.shot_ids[-1] + 1
            self.shot_ids.append(shot_id)
            self.samples[shot_id] = self.current

    def _target(self):
        return {"brew": 93.0, "steam": 150.0}.get(self.mode, 0.0)

    def _tick(self, dt):
        self.t += dt
        self.ticks += 1
        target = self._target()
        if self.mode != "standby" and self.temp < target - 0.5:
            self.heater = 100.0
            self.temp += 1.5 * dt
        else:
            self.heater = 20.0 if self.mode != "standby" else 0.0
            self.temp -= 0.05 * dt
        if self.steam_valve and self.t < self.coast_until:
            self.temp += 1.0 * dt
        elif self.steam_valve:
            self.temp -= 4.0 * dt
        if self.active:
            self.pump = 100.0
            if self.knob:
                self.pressure += (4.0 - self.pressure) * min(1.0, 2 * dt)
                self.flow = 2.5
            elif self.portafilter == "blind" and self.t < self.fill_until:
                self.pressure = self.fill_pressure
            elif self.portafilter == "blind":
                self.pressure = min(self.pressure + 0.6 * dt, 9.0)
                self.flow = 0.2
            else:
                self.pressure = 1.5
                self.flow = 4.0
                if self.temp > 93:
                    self.temp -= 2.0 * dt
            elapsed_ms = int((self.t - self.shot_started) * 1000)
            self.current.append({"time_ms": elapsed_ms, "pressure": round(self.pressure, 2)})
        else:
            self.pump = 0.0
            self.flow = 0.0
            self.pressure = max(0.0, self.pressure - 3.0 * dt)
        if self.error_at is not None and self.t >= self.error_at:
            self.error = 66
            self.active = False

    def _status(self):
        noise = 0.01 * ((self.ticks % 3) - 1) if self.pressure > 0.5 else 0.0
        pressure = self.frozen_pressure if self.frozen_pressure is not None and self.active else round(
            self.pressure + noise, 2)
        return {"mode": self.mode, "state": "ready", "state_message": "", "error": self.error, "profile": "Default",
                "temp": round(self.temp, 1), "target_temp": self._target(), "pressure": pressure,
                "flow": self.flow, "pump_power": self.pump, "heater_power": self.heater, "link": "uart",
                "warnings": [], "process": {"active": self.active, "stage": "brew"} if self.active else None}

    # What the drill reads.
    def clock(self):
        return self.t

    def first_status(self):
        return self._status()

    def next_status(self, timeout):
        if self.t > 4 * 3600:  # a wait that never ends would hang the test run
            raise AssertionError("the drill waited four model hours")
        self._tick(max(timeout, 0.01))
        return self._status()

    def versions(self):
        return {"module": "v1.10.0-mateuino4", "controller": "v1.10.0-mateuino4"}

    def log(self, since=None):
        start = since or 0
        end = len(self.log_text) if self.log_page is None else min(start + self.log_page, len(self.log_text))
        if since is None and self.log_page is not None:  # the module's answer without since: the newest page only
            start = max(0, len(self.log_text) - self.log_page)
            end = len(self.log_text)
        return "".join(line + "\n" for line in self.log_text[start:end]), end

    def shots(self, limit):
        if self.shots_fail:
            self.shots_fail -= 1
            raise gm.GmError("shot index answered 503")
        return [{"id": i} for i in sorted(self.shot_ids, reverse=True)[:limit] if i not in self.deleted]

    def shot(self, shot_id):
        return {}, self.samples.get(shot_id, [{"time_ms": 0, "pressure": 0.0}])

    def delete_shot(self, shot_id):
        self.deleted.append(shot_id)


class FakeKeys:
    def __init__(self, machine):
        self.machine = machine

    def poll(self):
        keys = self.machine.keys
        if keys and keys[0][0] <= self.machine.t:
            return keys.pop(0)[1]
        return None


def run(machine, steps=None, keep_shots=False):
    out = io.StringIO()
    d = drill.Drill(machine, FakeKeys(machine), out=out, color=False, hands=machine.hands)
    drill.run_drill(d, steps or drill.STEPS, keep_shots=keep_shots)
    return d, out.getvalue()


def verdicts(d, verdict):
    return [(step, name) for step, v, name, _detail in d.results if v == verdict]


class WholeDrillTests(unittest.TestCase):
    def test_a_healthy_machine_passes_every_step(self):
        m = FakeClassic()
        d, out = run(m)
        self.assertEqual(verdicts(d, drill.FAIL), [], out)
        self.assertEqual(verdicts(d, drill.WARN), [], out)
        passed = {name for _step, name in verdicts(d, drill.PASS)}
        for name in ("the brew rocker wakes the machine from Standby", "reaches brew temperature",
                     "pressure builds against the blind basket", "the brew rocker off stops the shot",
                     "the readings see the water leave (pressure falls or flow rises)",
                     "the steam rocker selects Steam", "reaches steam temperature",
                     "the boiler reading sees the steam draw", "the heater brings the boiler back up",
                     "the steam rocker off goes back to Brew", "controller log clean", "shot graphs"):
            self.assertIn(name, passed, out)
        self.assertEqual(m.mode, "brew")
        self.assertFalse(m.active)

    def test_the_drill_deletes_its_own_shots_only(self):
        m = FakeClassic()
        run(m)
        self.assertTrue(m.deleted)
        self.assertTrue(all(i > 101 for i in m.deleted))

    def test_keep_shots(self):
        m = FakeClassic()
        run(m, keep_shots=True)
        self.assertEqual(m.deleted, [])

    def test_a_dead_brew_rocker_fails_and_the_drill_goes_on(self):
        m = FakeClassic(mode="brew", temp=93)
        m.dead_brew_rocker = True
        self.press_after(m, "brew_on", "esc")  # the owner sees nothing happen and ends the step
        d, out = run(m, [s for s in drill.STEPS if s.name in ("blind", "steam")])
        self.assertIn(("blind", "ended with Esc while waiting for the shot to start"), verdicts(d, drill.FAIL), out)
        self.assertIn(("steam", "the steam rocker selects Steam"), verdicts(d, drill.PASS), out)

    def test_an_error_during_a_shot_is_a_fail(self):
        m = FakeClassic(mode="brew", temp=93)
        m.error_at = 8.0
        d, out = run(m, [s for s in drill.STEPS if s.name == "blind"])
        self.assertIn(("blind", "the machine reports an error"), verdicts(d, drill.FAIL), out)
        self.assertIn(("final", "no error on the machine now"), verdicts(d, drill.FAIL), out)

    def test_a_frozen_pressure_is_a_warning(self):
        m = FakeClassic(mode="brew", temp=93)
        m.frozen_pressure = 8.5
        d, out = run(m, [s for s in drill.STEPS if s.name == "blind"])
        self.assertIn(("blind", "pressure reading did not move while the pump ran"), verdicts(d, drill.WARN), out)

    def test_q_stops_the_steps_and_still_runs_the_final_checks(self):
        m = FakeClassic()
        m.keys = [(1.0, "q")]
        d, out = run(m)
        self.assertIn(("wake", "steps stopped"), verdicts(d, drill.INFO), out)
        self.assertIn(("final", "controller log clean"), verdicts(d, drill.PASS), out)

    def test_a_step_waits_without_a_time_limit_until_esc(self):
        m = FakeClassic()
        m.keys = [(600.0, "esc")]  # ten minutes of nothing happening
        d = drill.Drill(m, FakeKeys(m), out=io.StringIO(), color=False, hands=lambda action: None)  # nobody acts
        drill.run_drill(d, [s for s in drill.STEPS if s.name in ("wake", "heat")])
        out = d.out.getvalue()
        self.assertIn(("wake", "ended with Esc while waiting for Brew mode"), verdicts(d, drill.FAIL), out)
        self.assertGreaterEqual(m.t, 600.0)
        self.assertIn(("heat", "not in Brew, cannot heat for a shot"), verdicts(d, drill.FAIL), out)

    def test_a_slow_heat_up_is_a_warning_and_the_drill_waits_for_it(self):
        m = FakeClassic(mode="brew", temp=30)
        original = m._tick

        def slow(dt):
            original(dt)
            m.temp -= 1.45 * dt if m.heater > 50 else 0  # 0.05 C/s instead of 1.5 while it heats

        m._tick = slow
        d, out = run(m, [s for s in drill.STEPS if s.name == "heat"])
        self.assertIn(("heat", "reaches brew temperature"), verdicts(d, drill.WARN), out)
        self.assertGreater(m.t, drill.BREW_HEAT_S)

    def test_esc_in_a_shot_waits_for_it_to_stop_before_the_next_step(self):
        m = FakeClassic(mode="brew", temp=93)
        m.portafilter = "blind"
        m.frozen_pressure = 3.0  # never reaches 7 bar in the first shot
        original = m.hands
        calls = []

        def hands(a):
            calls.append(a)
            if a == "brew_on" and calls.count("brew_on") == 1:
                m.keys.append((m.t + 0.5, "esc"))
            if a == "brew_off" and calls.count("brew_off") == 1:
                m.keys.append((m.t + 3.0, "noop"))  # the owner takes a few seconds to flip it
                m.off_at = m.t + 3.0
                return None
            return original(a)

        m.hands = hands
        m.off_at = None
        tick = m._tick

        def ticking(dt):
            tick(dt)
            if m.off_at is not None and m.t >= m.off_at:
                m.off_at = None
                m.frozen_pressure = None
                original("brew_off")

        m._tick = ticking
        d, out = run(m, [s for s in drill.STEPS if s.name in ("blind", "bleed")])
        bleed = out[out.index("== bleed"):]
        self.assertIn("waiting for the shot to start", bleed)
        self.assertGreater(calls.count("brew_on"), 1)  # the bleed asked for its own shot
        self.assertLess(out.index("waiting for the shot to stop"), out.index("== bleed"), out)

    def test_giving_up_on_a_running_shot_stops_the_steps(self):
        m = FakeClassic(mode="brew", temp=93)
        m.portafilter = "blind"
        m.frozen_pressure = 3.0
        original = m.hands

        def hands(a):
            if a == "brew_on":
                m.keys.append((m.t + 0.5, "esc"))
            if a == "brew_off":  # the rocker does nothing; the owner gives up with q
                m.keys.append((m.t + 0.5, "q"))
                return None
            return original(a)

        m.hands = hands
        d, out = run(m, [s for s in drill.STEPS if s.name in ("blind", "bleed")])
        self.assertIn(("blind", "a shot was still running when the drill gave up waiting for it"),
                      verdicts(d, drill.FAIL), out)
        self.assertNotIn("== bleed", out)
        self.assertEqual(out.count("A shot is still running"), 1, out)
        self.assertNotIn(("bleed", "the brew rocker starts a shot"), verdicts(d, drill.PASS), out)
        self.assertIn(("final", "no error on the machine now"), verdicts(d, drill.PASS), out)

    def test_esc_in_a_shot_says_how_to_stop_it(self):
        m = FakeClassic(mode="brew", temp=93)
        m.portafilter = "blind"
        m.frozen_pressure = 3.0  # never reaches 7 bar
        self.press_after(m, "brew_on", "esc")
        d, out = run(m, [s for s in drill.STEPS if s.name == "blind"])
        self.assertIn("A shot is still running", out)
        self.assertFalse(m.active)

    def test_the_draw_counts_from_the_peak_and_says_when_to_close(self):
        m = FakeClassic(mode="steam", temp=150)
        m.coast_until = 4.0  # still rising for 4 s after the knob opens
        d, out = run(m, [s for s in drill.STEPS if s.name == "draw"])
        self.assertIn(("draw", "the boiler reading sees the steam draw"), verdicts(d, drill.PASS), out)
        self.assertIn(("draw", "the heater brings the boiler back up"), verdicts(d, drill.PASS), out)
        self.assertIn("Close the STEAM knob now.", out)
        self.assertFalse(m.steam_valve)
        self.assertLess(m.t, 30, out)  # the knob was closed about 0.5 s after the 2 C drop, not after a fixed time

    def test_a_draw_the_reading_does_not_see_waits_for_esc_and_still_says_close(self):
        m = FakeClassic(mode="steam", temp=150)
        original = m.hands
        m.hands = lambda action: None if action == "steam_open" else original(action)
        m.keys = [(120.0, "esc")]
        d, out = run(m, [s for s in drill.STEPS if s.name == "draw"])
        self.assertIn(("draw", "ended with Esc while waiting for the boiler reading to drop 2 C"),
                      verdicts(d, drill.WARN), out)
        self.assertGreaterEqual(m.t, 120.0)
        self.assertIn("Close the STEAM knob now.", out)
        self.assertNotIn("Enter", out)

    def test_nothing_pumps_water_after_steam(self):
        m = FakeClassic()
        d, out = run(m)
        after = out[out.index("== steam:"):]
        self.assertNotIn("Flip the BREW rocker ON", after, out)
        self.assertEqual(m.mode, "brew")

    def press_after(self, m, action, key):
        """Press `key` half a second after the drill asks for `action`."""
        original = m.hands

        def hands(a):
            if a == action:
                m.keys.append((m.t + 0.5, key))
            return original(a)

        m.hands = hands

    def test_esc_during_the_draw_still_says_close(self):
        m = FakeClassic(mode="steam", temp=150)
        m.coast_until = 30.0
        self.press_after(m, "steam_open", "esc")
        d, out = run(m, [s for s in drill.STEPS if s.name in ("draw", "steam-off")])
        self.assertIn(("draw", "ended with Esc while waiting for the boiler reading to drop 2 C"),
                      verdicts(d, drill.WARN), out)
        self.assertLess(out.index("Close the STEAM knob now."), out.index("ended with Esc"), out)
        self.assertFalse(m.steam_valve)

    def test_quit_with_the_knob_open_in_a_shot_still_says_close(self):
        m = FakeClassic(mode="brew", temp=93)
        m.portafilter = "blind"
        self.press_after(m, "knob_open", "q")
        d, out = run(m, [s for s in drill.STEPS if s.name == "bleed"])
        self.assertIn("Close the STEAM knob now.", out)
        self.assertFalse(m.knob)

    def test_pressure_left_from_the_last_shot_must_fall_and_build_again(self):
        m = FakeClassic(mode="brew", temp=93)
        m.portafilter = "blind"
        m.residual = 11.5
        d, out = run(m, [s for s in drill.STEPS if s.name == "bleed"])
        self.assertIn(("bleed", "pressure builds against the blind basket"), verdicts(d, drill.PASS), out)
        self.assertNotIn("after 0 s", out)

    def test_pressure_that_never_falls_is_not_a_pass(self):
        m = FakeClassic(mode="brew", temp=93)
        m.portafilter = "blind"
        m.residual = m.fill_pressure = 11.5
        m.fill_until = 1e9
        original = m.hands

        def hands(a):
            result = original(a)
            m.fill_until = 1e9
            return result

        m.hands = hands
        d, out = run(m, [s for s in drill.STEPS if s.name == "bleed"])
        self.assertIn(("bleed", "pressure builds against the blind basket"), verdicts(d, drill.INFO), out)
        self.assertNotIn(("bleed", "pressure builds against the blind basket"), verdicts(d, drill.PASS), out)
        self.assertEqual(verdicts(d, drill.WARN), [], out)  # no check runs on a plateau the pump did not build
        self.assertNotIn("Open the STEAM knob", out)
        self.assertFalse(m.active)

    def test_a_fault_line_logged_during_the_drill_is_found(self):
        m = FakeClassic(mode="brew", temp=93)
        m.log_text.append("[5000][E][ZeroCross] No zero-cross edge for 26 ms with the gate high and the pump on: gate "
                          "held off until restart")
        d, out = run(m, [s for s in drill.STEPS if s.name == "blind"])
        self.assertIn(("final", "zero-cross trip (#163)"), verdicts(d, drill.FAIL), out)


    def test_no_shot_list_at_the_start_deletes_nothing(self):
        m = FakeClassic(mode="brew", temp=93)
        m.shots_fail = 1
        d, out = run(m, [s for s in drill.STEPS if s.name == "blind"])
        self.assertEqual(m.deleted, [], out)
        self.assertIn(("start", "shot index not read at the start"), verdicts(d, drill.WARN), out)

    def test_the_final_checks_read_the_whole_ring(self):
        m = FakeClassic(mode="brew", temp=93)
        m.log_page = 2
        m.log_text.insert(0, "[10][E][boot] stop=task-stall code=11 count=1 boots=1 upms=2000 ipsr=0 task=brew")
        m.log_text += [f"[{2000 + i}][I][ADSAdc] SPS ch0=500.0 ch1=0.0 ch2=0.0 ch3=0.0 errors=0 missed=0"
                       for i in range(9)]
        d = drill.Drill(m, FakeKeys(m), out=io.StringIO(), color=False)
        drill.run_check(d, 5)
        self.assertIn(("final", "task watchdog stop (#174)"), verdicts(d, drill.FAIL), d.out.getvalue())


class LogScanTests(unittest.TestCase):
    def scan(self, *lines):
        return {(v, n) for v, n, _d in drill.scan_log(list(lines))}

    def test_a_clean_boot_is_clean(self):
        self.assertEqual(self.scan("[1][I][boot] reset=por,bor,pin csr=0x0e000000", "[2][I][boot] stop=none",
                                   "[3][W][GaggiMateController] Heater rise check is off in this build (T-95)",
                                   "[4][I][ADSAdc] SPS ch0=500.0 ch1=0.0 ch2=0.0 ch3=0.0 errors=0 missed=0"), set())

    def test_each_fault(self):
        found = self.scan(
            "[1][E][boot] stop=task-stall code=11 count=1 boots=1 upms=2000 ipsr=0 task=brew",
            "[1][I][boot] reset=iwdg,pin csr=0x24000000",
            "[2][E][GaggiMateController] No pressure reading for 1141 ms while the pump regulates on it: outputs off, "
            "error 66",
            "[3][W][PressureGuard] Pressure samples again after none for 5002 ms",
            "[4][I][ADSAdc] SPS ch0=480.0 ch1=0.0 ch2=0.0 ch3=0.0 errors=3 missed=0",
            "[5][E][Something] unexpected")
        self.assertIn((drill.FAIL, "fail-safe stop reported at boot"), found)
        self.assertIn((drill.FAIL, "task watchdog stop (#174)"), found)
        self.assertIn((drill.WARN, "watchdog reset"), found)
        self.assertIn((drill.FAIL, "stale pressure stop, error 66 (#164)"), found)
        self.assertIn((drill.WARN, "pressure samples came back after a gap (#164)"), found)
        self.assertIn((drill.WARN, "ADC read errors (#164)"), found)
        self.assertIn((drill.WARN, "other error lines in the log"), found)

    def test_an_output_back_on_under_an_error_is_a_fail_in_either_wording(self):
        for line in ("[1][E][GaggiMateController] Output back on while error 66 refuses commands: stopping heater, pump "
                     "and valve again",
                     "[1][E][GaggiMateController] Output back on while a latched error stands: stopping heater, pump and "
                     "valve again"):
            self.assertEqual(self.scan(line), {(drill.FAIL, "output came back on under an error that refuses commands")})

    def test_a_heater_rise_trip_is_a_fail(self):
        line = ("[1][E][GaggiMateController] Heater runaway: output 100% for 30 s, reading 21.50 C, lowest 21.25 C, from "
                "21.50 C, needs +3 C. Thermocouple off the boiler?")
        self.assertEqual(self.scan(line), {(drill.FAIL, "heater-rise trip (#351)")})

    def test_known_error_lines_are_not_counted_twice(self):
        found = self.scan("[1][E][ZeroCross] Gate high before any zero-cross edge: gate held off until restart")
        self.assertEqual(found, {(drill.FAIL, "zero-cross trip (#163)")})


class ShotScanTests(unittest.TestCase):
    @staticmethod
    def shot(*pressures):
        return [{"time_ms": i * 250, "pressure": p} for i, p in enumerate(pressures)]

    def test_zeros_at_the_start_and_end_are_normal(self):
        self.assertEqual(drill.shot_problems(self.shot(0, 0, 3, 8.5, 9, 9, 4, 0, 0)), [])

    def test_a_dropout_mid_shot(self):
        problems = drill.shot_problems(self.shot(0, 3, 8.5, 0, 8.6, 9, 0))
        self.assertEqual(len(problems), 1)
        self.assertIn("0 bar at 0.8 s", problems[0])

    def test_over_the_opv(self):
        self.assertIn("pressure peaked at 13.0 bar", drill.shot_problems(self.shot(0, 9, 13.0, 0)))


class CliTests(unittest.TestCase):
    def test_unknown_step(self):
        self.assertEqual(drill.main(["--steps", "nope"]), gm.EXIT_FAIL)

    def test_list(self):
        self.assertEqual(drill.main(["--list"]), gm.EXIT_OK)


if __name__ == "__main__":
    unittest.main()
