#!/usr/bin/env python3
"""drill.py: a guided check of the machine, done by hand at the machine, that reads it live over Wi-Fi.

The owner works the rockers and the steam knob; the drill says what to do next, waits until the readings show it was
done, checks what the machine did, and tells the owner when to stop. No coffee is needed: the shots run against the
blind basket. It sends no mode, brew or flush command, so the rockers are what is tested. The one thing it changes is
the shot history: at the end it deletes the shots it made, unless --keep-shots.

    python fork/scripts/bench/drill.py                  the standard drill, about 10 minutes from a warm machine
    python fork/scripts/bench/drill.py --list           the steps and what each checks
    python fork/scripts/bench/drill.py --steps blind,steam,steam-off
    python fork/scripts/bench/drill.py --check          no drill: the error code, the controller log and the last shots

Keys while it runs: Esc = end this step (what it was waiting for is recorded as not seen), q = stop and go to the
final checks. A step waits as long as it takes for the readings to show what it asked for; only Esc ends it early.
Each run writes a report, the readings and the controller log to ~/gaggimate-drills/ (outside the repo).
Exit status: 0 no FAIL, 1 a FAIL, 2 machine not reachable.

Adding a step: write a function that takes the Drill, using act() for what the owner does, wait() and pause() for the
readings and check() for a verdict, and add it to STEPS. fork/docs/runbooks/machine-drill.md has the owner's side.
"""

import argparse
import contextlib
import datetime
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gm  # noqa: E402

PASS, WARN, FAIL, INFO = "PASS", "WARN", "FAIL", "INFO"

# Limits. BENCH values are from the owner's Classic (fork/docs/hardware/gaggia-classic.md).
BLIND_PRESSURE_BAR = 7.0  # a blind shot reached about 8.5 bar within 25 s (BENCH 2026-12-09)
# Slower than these is a WARN, not the end of the step: the drill waits for the reading however long it takes.
BLIND_BUILD_S = 40
BREW_HEAT_S = 900
STEAM_HEAT_S = 420  # 93 to 154 C took about 2 min (BENCH 2026-12-09)
STEAM_RECOVER_S = 120
OPV_LIMIT_BAR = 12.5  # Water mode with the knob shut read 10.4 to 11.4 bar (BENCH 2026-12-09)
STEAM_DRAW_DROP_C = 2.0  # below the highest reading since the knob was opened: the boiler still rises then
NEAR_CUTOFF_C = 165.0  # the controller's latched stop is at 170 C filtered (AGENTS.md hard rule 1)
FROZEN_PRESSURE_S = 3.0  # the same pressure, to the last digit, while the pump runs
LOG_POLL_S = 2.0
# Where each run's report, readings and controller log go: outside the repo (AGENTS.md hard rule 4). Fixed, not an
# option, so that no path from the command line reaches a file write.
REPORT_DIR = os.path.join(os.path.expanduser("~"), "gaggimate-drills")
REDRAW_S = 0.25


class Quit(Exception):
    """The owner pressed q: stop the steps and run the final checks."""


class EndStep(Exception):
    """The owner pressed Esc: end this step. `what` is what it was waiting for, recorded with `verdict` as not seen."""

    def __init__(self, what=None, verdict=INFO):
        super().__init__(what)
        self.what, self.verdict = what, verdict


def num(status, key):
    value = status.get(key)
    return float(value) if isinstance(value, (int, float)) and not isinstance(value, bool) else None


def active(status):
    process = status.get("process")
    return bool(process and process.get("active"))


def pressure(status):
    return num(status, "pressure") or 0.0


def temp(status):
    return num(status, "temp") or 0.0


# ---------------------------------------------------------------------------------------------------------------------
# What the drill reads, and the owner's keys. Tests replace both.
# ---------------------------------------------------------------------------------------------------------------------

class LiveMachine:
    """The machine through gm.Machine."""

    def __init__(self, machine):
        self.m = machine

    def clock(self):
        return time.monotonic()

    def first_status(self):
        return self.m.status(timeout=10)

    def next_status(self, timeout):
        """The status after the next status message, or None if none came within `timeout` seconds."""
        deadline = time.monotonic() + timeout
        while (remaining := deadline - time.monotonic()) > 0:
            message = self.m.receive(remaining)
            if message and message.get("tp") == "evt:status":
                return gm.decode_status(self.m.raw_status)
        return None

    def versions(self):
        return gm.versions(gm.ota_info(self.m))

    def log(self, since=None):
        """(text, next) of the controller log, or None if the build has no remote log."""
        query = f"?since={since}" if since is not None else ""
        status, headers, body = self.m.http("GET", "/api/controller/log" + query, timeout=5)
        if status == 404:
            return None
        if status >= 400:
            raise gm.GmError(f"controller log answered {status}")
        return body.decode("utf-8", errors="replace"), int(headers.get("X-Log-Next", 0))

    def shots(self, limit):
        status, _h, body = self.m.http("GET", f"/api/history/recent.bin?limit={limit}")
        if status >= 400:
            raise gm.GmError(f"shot index answered {status}")
        return gm.parse_index(body)

    def shot(self, shot_id):
        return gm.fetch_shot(self.m, shot_id)

    def delete_shot(self, shot_id):
        reply = self.m.request("req:history:delete", {"id": str(shot_id)})
        if reply.get("error"):
            raise gm.GmError(reply["error"])


class Keys:
    """Single keys without Enter on Windows; whole lines elsewhere."""

    def poll(self):
        if os.name == "nt":
            import msvcrt

            if not msvcrt.kbhit():
                return None
            key = msvcrt.getwch()
            if key in ("\x00", "\xe0"):  # an arrow or function key: two characters, neither one ours
                msvcrt.getwch()
                return None
            if key == "\x1b":
                return "esc"
            return "enter" if key in ("\r", "\n") else key.lower()
        import select

        if not select.select([sys.stdin], [], [], 0)[0]:
            return None
        line = sys.stdin.readline().strip().lower()
        if line in ("\x1b", "esc", "e"):
            return "esc"
        return line[:1] if line else "enter"


# ---------------------------------------------------------------------------------------------------------------------
# The drill
# ---------------------------------------------------------------------------------------------------------------------

class Drill:
    def __init__(self, source, keys, out=sys.stdout, color=None, hands=None, readings=None):
        self.source = source
        self.keys = keys
        self.out = out
        self.tty = hasattr(out, "isatty") and out.isatty()
        self.color = self.tty if color is None else color
        self.hands = hands  # the simulator's stand-in for the owner: called with each act()'s action
        self.readings = readings  # a file that gets every status as one JSON line
        self.results = []  # (step, verdict, name, detail)
        self.history = []  # (clock, status)
        self.log_lines = []
        self.log_next = None
        self.has_log = True
        self.step = "start"
        self.status = {}
        self.shots_before = set()
        self.shot_given_up = False
        self._last_log_poll = 0.0
        self._last_draw = 0.0
        self._drawn = False
        self._seen = set()  # monitor findings already reported, by key
        self._frozen = None  # (value, since) of a pressure that does not move while the pump runs
        self._peak_this_process = 0.0
        self._link = None
        self._waiting = (None, INFO)  # what the current wait is for, and the verdict if the owner ends it with Esc

    # --- output ------------------------------------------------------------------------------------------------------

    def _paint(self, text, code):
        return f"\x1b[{code}m{text}\x1b[0m" if self.color else text

    def _clear_line(self):
        if self._drawn:
            self.out.write("\r\x1b[2K" if self.color else "\n")
            self._drawn = False

    def print(self, text=""):
        self._clear_line()
        self.out.write(text + "\n")
        self.out.flush()

    def note(self, text):
        self.print("    " + text)

    def act(self, action, text):
        """Tell the owner what to do next."""
        self.print(self._paint(">>> " + text, "1;33") + ("\a" if self.tty else ""))
        if self.hands:
            self.hands(action)

    @contextlib.contextmanager
    def opened(self, action, text, close_action, close_text):
        """Ask the owner to open something for the length of a `with` block. The close prompt comes when the block is
        left, also on s, q or an error, so a knob is never left open without being told to close it."""
        self.act(action, text)
        try:
            yield
        finally:
            self.act(close_action, close_text)

    def check(self, verdict_if_not, name, ok, detail=""):
        verdict = PASS if ok else verdict_if_not
        self.record(verdict, name, detail)
        return ok

    def record(self, verdict, name, detail=""):
        self.results.append((self.step, verdict, name, detail))
        color = {PASS: "32", WARN: "33", FAIL: "1;31", INFO: "36"}[verdict]
        self.print(f"  {self._paint(verdict, color)} {name}" + (f": {detail}" if detail else ""))

    def _draw(self):
        if not self.tty or not self.status:
            return
        line = f"  [{self.step}] " + gm.line_for(self.status)
        width = 120
        try:
            width = os.get_terminal_size(self.out.fileno()).columns
        except (OSError, ValueError, AttributeError):
            pass
        self.out.write("\r\x1b[2K" + line[:max(width - 1, 20)])
        self.out.flush()
        self._drawn = True

    # --- reading ------------------------------------------------------------------------------------------------------

    def now(self):
        return self.source.clock()

    def window(self, since):
        return [s for t, s in self.history if t >= since]

    def _take(self, status):
        self.status = status
        t = self.now()
        self.history.append((t, status))
        if self.readings:
            self.readings.write(json.dumps({"time": datetime.datetime.now().isoformat(timespec="milliseconds"),
                                            "step": self.step, **status}, ensure_ascii=False) + "\n")
        self._monitor(status, t)

    def _once(self, key, verdict, name, detail):
        if key not in self._seen:
            self._seen.add(key)
            self.record(verdict, name, detail)

    def _monitor(self, s, t):
        """Checks that hold through the whole drill."""
        error = s.get("error") or 0
        if error:
            self._once(("error", error), FAIL, "the machine reports an error",
                       f"error {error} {s.get('state_message') or ''}".strip())
        if temp(s) >= NEAR_CUTOFF_C:
            self._once(("hot",), FAIL, "boiler reading near the 170 C cut-off", f"{temp(s):.1f} C")
        link = s.get("link")
        if self._link is None:
            self._link = link
        elif link != self._link:
            self._once(("link", link), WARN, "the link to the controller changed", f"{self._link} -> {link}")
        pump_on = (num(s, "pump_power") or 0) > 0
        p = num(s, "pressure")
        if active(s):
            self._peak_this_process = max(self._peak_this_process, p or 0)
            if pump_on and p == 0 and self._peak_this_process >= 2:
                self._once(("dropout", self.step), WARN, "pressure read 0 bar in the middle of a shot",
                           "a stale reading shows as 0 bar (#164); a wide-open steam knob can also do it")
        else:
            self._peak_this_process = 0.0
        if pump_on and p is not None and p > 0.5:
            if self._frozen and self._frozen[0] == p:
                if t - self._frozen[1] >= FROZEN_PRESSURE_S:
                    self._once(("frozen", self.step), WARN, "pressure reading did not move while the pump ran",
                               f"{p} bar for {t - self._frozen[1]:.0f} s")
            else:
                self._frozen = (p, t)
        else:
            self._frozen = None

    def _poll_log(self):
        if not self.has_log or self.now() - self._last_log_poll < LOG_POLL_S:
            return
        self._last_log_poll = self.now()
        try:
            got = self.source.log(self.log_next)
        except gm.GmError:
            return
        if got is None:
            self.has_log = False
            return
        text, self.log_next = got
        for line in text.splitlines():
            if not line.strip():
                continue
            self.log_lines.append(line)
            level = log_level(line)
            if level in ("E", "W") and not any(re.search(p, line) for p in LOG_EXPECTED):
                self.print(self._paint("    log: " + line, "31" if level == "E" else "33"))

    def _keys(self):
        key = self.keys.poll()
        if key == "q":
            raise Quit()
        if key == "esc":
            raise EndStep(*self._waiting)

    def wait(self, what, until, timeout=None, unless=None, on_esc=WARN):
        """Read until `until(status)` holds. Returns "met", "ended" (`unless` held first) or, only with a `timeout`,
        "timeout". Without one it waits as long as it takes: Esc ends the step, recording `what` as not seen with the
        verdict `on_esc`. A timeout is only for a check whose time is the point (the pump stops within 3 s). Every
        status read goes through the monitors."""
        deadline = self.now() + timeout if timeout is not None else None
        self._waiting = (what, on_esc)
        self.note(f"waiting for {what} ..." + ("" if timeout is not None else " (Esc ends this step)"))
        try:
            return self._wait(until, deadline, unless)
        finally:
            self._waiting = (None, INFO)

    def _wait(self, until, deadline, unless):
        while True:
            if self.status and until(self.status):
                return "met"
            if self.status and unless and unless(self.status):
                return "ended"
            self._keys()
            if deadline is not None and self.now() >= deadline:
                return "timeout"
            left = REDRAW_S if deadline is None else min(REDRAW_S, max(deadline - self.now(), 0.01))
            status = self.source.next_status(left)
            if status is not None:
                self._take(status)
            self._poll_log()
            if self.now() - self._last_draw >= REDRAW_S:
                self._last_draw = self.now()
                self._draw()

    def pause(self, seconds, what=None, unless=None):
        """Keep reading for `seconds`; returns False if `unless(status)` came true first."""
        if what:
            self.note(what)
        return self._quiet_wait(self.now() + seconds, unless) != "ended"

    def _quiet_wait(self, end, unless):
        while self.now() < end:
            if self.status and unless and unless(self.status):
                return "ended"
            self._keys()
            status = self.source.next_status(min(REDRAW_S, max(end - self.now(), 0.01)))
            if status is not None:
                self._take(status)
            self._poll_log()
            if self.now() - self._last_draw >= REDRAW_S:
                self._last_draw = self.now()
                self._draw()
        return "met"


def read_whole_log(source, max_requests=8):
    """(text, next) of the whole ring the module keeps, oldest first, or None without a remote log. Without `since`
    the module answers only the newest 16 KB; from since=0 it starts at the oldest byte kept, 16 KB per request."""
    got = source.log(0)
    if got is None:
        return None
    parts, (text, after) = [], got
    for _ in range(max_requests):
        if not text.strip():
            break
        parts.append(text)
        got = source.log(after)
        if got is None or got[1] == after:
            break
        text, after = got
    return "".join(parts), after


def log_span(lines):
    """The controller's own stamps (ms since its boot) of the first and last line, for the report."""
    stamps = [m.group(1) for line in (lines[:1] + lines[-1:]) if (m := re.match(r"\[(\d+)\]", line))]
    return f", controller stamps {stamps[0]} to {stamps[-1]} ms" if len(stamps) == 2 else ""


def log_level(line):
    match = re.match(r"\[\d+\]\[([EWIDV])\]", line)
    return match.group(1) if match else None


# ---------------------------------------------------------------------------------------------------------------------
# Shot helpers shared by the steps
# ---------------------------------------------------------------------------------------------------------------------

def start_shot(d):
    d.act("brew_on", "Flip the BREW rocker ON.")
    d.wait("the shot to start", active, on_esc=FAIL)
    return d.check(FAIL, "the brew rocker starts a shot", True)


def stop_shot(d, ask="Flip the BREW rocker OFF now."):
    if not active(d.status):
        d.note("The profile ended the shot by itself.")
        d.act("brew_off", "Flip the BREW rocker OFF.")
        d.pause(3)
        return
    d.act("brew_off", ask)
    asked = d.now()
    d.wait("the shot to stop", lambda s: not active(s), on_esc=FAIL)
    d.check(FAIL, "the brew rocker off stops the shot", True, f"{d.now() - asked:.1f} s after the prompt")
    stopped = d.now()
    result = d.wait("the pump to stop", lambda s: (num(s, "pump_power") or 0) == 0, 3)
    d.check(FAIL, "the pump stops with the shot", result == "met", f"pump {num(d.status, 'pump_power')}")
    # Not a check: the sensor reads the line into the boiler, which the three-way valve does not vent, so after a blind
    # shot it can stay high while the sealed boiler heats (11.5 bar 10 s after a stop, BENCH 2026-12-11).
    d.pause(5)
    d.record(INFO, "pressure after the shot", f"{pressure(d.status):.1f} bar {d.now() - stopped:.0f} s after the stop")


def stop_running_shot(d, quit_if_left=True):
    """After Esc or q in the middle of a shot: say how to end it, and wait until it has ended, so that the next step
    does not take this shot for its own. Esc or q here gives up waiting: that is a FAIL, and with `quit_if_left` it
    stops the steps (raises Quit), because every step after would start inside the running shot."""
    if not active(d.status) or d.shot_given_up:
        return
    d.act("brew_off", "A shot is still running: flip the BREW rocker OFF (or stop it in the web UI).")
    try:
        d.wait("the shot to stop", shot_ended)
    except (EndStep, Quit):
        d.shot_given_up = True  # asked once and given up: not asked again on the way out
        d.record(FAIL, "a shot was still running when the drill gave up waiting for it")
        if quit_if_left:
            raise Quit() from None


def shot_ended(s):
    return not active(s)


def build_pressure(d):
    """Wait for the blind-basket pressure; returns the clock when it was reached, or None."""
    if pressure(d.status) >= BLIND_PRESSURE_BAR:
        # The boiler held the last shot's pressure. Opening the valve to the empty group lets it fall first; only a rise
        # after that is the pump's.
        held = pressure(d.status)
        result = d.wait("the leftover pressure to fall as the group fills", lambda s: pressure(s) < BLIND_PRESSURE_BAR,
                        5, unless=shot_ended)
        if result != "met":
            # None either way: a plateau taken from the held pressure is not the pump's, and checks built on it
            # would fail a working machine.
            d.record(INFO, "pressure builds against the blind basket",
                     f"not checked: {held:.1f} bar held from the last shot did not fall")
            return None
    started = d.now()
    result = d.wait(f"pressure of {BLIND_PRESSURE_BAR:g} bar", lambda s: pressure(s) >= BLIND_PRESSURE_BAR,
                    unless=shot_ended)
    peak = max([pressure(s) for s in d.window(started)] + [pressure(d.status)])
    took = d.now() - started
    d.check(WARN, "pressure builds against the blind basket", result == "met" and took <= BLIND_BUILD_S,
            f"{peak:.1f} bar after {took:.0f} s (BENCH: about 8.5 bar within 25 s)")
    return d.now() if result == "met" else None


# ---------------------------------------------------------------------------------------------------------------------
# The steps
# ---------------------------------------------------------------------------------------------------------------------

def step_wake(d):
    mode = d.status.get("mode")
    if mode == "brew":
        d.note("Already in Brew.")
        return
    if mode == "steam":
        d.act("steam_off", "Flip the STEAM rocker OFF.")
        d.wait("Brew mode", lambda s: s.get("mode") == "brew", on_esc=FAIL)
        d.check(FAIL, "the steam rocker off goes back to Brew", True)
        return
    if mode != "standby":
        d.act("web_brew", f"The machine is in {mode}: choose Brew in the web UI.")
        d.wait("Brew mode", lambda s: s.get("mode") == "brew", on_esc=FAIL)
        d.check(FAIL, "back in Brew", True)
        return
    woke = d.now()
    d.act("brew_on_off", "Flip the BREW rocker ON, then OFF again. From Standby the first flip only wakes the machine.")
    d.wait("Brew mode", lambda s: s.get("mode") == "brew", on_esc=FAIL)
    d.check(FAIL, "the brew rocker wakes the machine from Standby", True)
    d.pause(3)
    shot = any(active(s) for s in d.window(woke))
    d.check(WARN, "the wake starts no shot", not shot, "a shot ran: the rocker may have been left on" if shot else "")


def step_heat(d):
    if d.status.get("mode") != "brew":
        d.record(FAIL, "not in Brew, cannot heat for a shot", f"mode {d.status.get('mode')}")
        return
    target = num(d.status, "target_temp") or 93.0
    start, began = temp(d.status), d.now()
    if start >= target - 1.5:
        d.note(f"Already at brew temperature ({start:.1f} of {target:.0f} C).")
        return
    d.note(f"Heating from {start:.0f} to {target:.0f} C, about 2 minutes from cold. Nothing to do; meanwhile put the "
           "BLIND basket in the portafilter.")
    d.wait("brew temperature", lambda s: temp(s) >= target - 1.5, on_esc=FAIL)
    d.check(WARN, "reaches brew temperature", d.now() - began <= BREW_HEAT_S,
            f"{start:.1f} to {temp(d.status):.1f} C in {d.now() - began:.0f} s, target {target:.0f} C")
    if start < target - 5:
        heat = max((num(s, "heater_power") or 0 for s in d.window(began)), default=0)
        d.check(WARN, "the heater drove the rise", heat > 0, f"heater output up to {heat:g} %")


def step_blind(d):
    d.act("blind_in", "Lock in the portafilter with the BLIND basket, drip tray in place.")
    if not start_shot(d):
        return
    reached = build_pressure(d)
    if reached is not None:
        d.pause(8, "holding the pressure for 8 s", unless=shot_ended)
        peak = max((pressure(s) for s in d.window(reached)), default=0.0)
        d.check(WARN, "the pressure stays under the OPV's limit", peak <= OPV_LIMIT_BAR,
                f"peak {peak:.1f} bar (limit {OPV_LIMIT_BAR:g})")
    stop_shot(d)


def step_bleed(d):
    d.act("wand_tray", "Blind basket still in. Point the steam wand over the drip tray.")
    if not start_shot(d):
        return
    reached = build_pressure(d)
    if reached is None:
        stop_shot(d)
        return
    d.pause(3, "letting the pressure settle", unless=shot_ended)
    held = d.window(d.now() - 3) or [d.status]
    plateau = sum(pressure(s) for s in held) / len(held)
    flow = sum(num(s, "flow") or 0 for s in held) / len(held)
    with d.opened("knob_open", "Open the STEAM knob a quarter turn and keep it open; I will say when to close it. "
                  "Hot water comes out of the wand.", "knob_close", "Close the STEAM knob now."):
        opened = d.now()
        result = d.wait("the water to leave through the wand",
                        lambda s: pressure(s) <= plateau - 1.0 or (num(s, "flow") or 0) >= flow + 0.5,
                        unless=shot_ended)
        if result != "ended":
            d.check(WARN, "the readings see the water leave (pressure falls or flow rises)", result == "met",
                    f"before: {plateau:.1f} bar, {flow:.2f} ml/s")
            d.pause(5, "keeping it open for 5 s", unless=shot_ended)
            bleed = d.window(opened) or [d.status]
            d.record(INFO, "with the knob open",
                     f"{min(pressure(s) for s in bleed):.1f} to {max(pressure(s) for s in bleed):.1f} bar, flow up "
                     f"to {max(num(s, 'flow') or 0 for s in bleed):.2f} ml/s, pump up to "
                     f"{max(num(s, 'pump_power') or 0 for s in bleed):.0f} %")
    if result == "ended":
        d.record(WARN, "the shot ended while the knob was open")
        stop_shot(d)
        return
    result = d.wait("the pressure to come back", lambda s: pressure(s) >= plateau - 0.7, unless=shot_ended)
    if result != "ended":
        d.check(WARN, "the pressure comes back when the knob closes", result == "met",
                f"{pressure(d.status):.1f} bar, {plateau:.1f} before")
    stop_shot(d)


def step_steam(d):
    d.act("steam_on", "Flip the STEAM rocker ON. Keep the steam knob shut.")
    d.wait("Steam mode", lambda s: s.get("mode") == "steam", on_esc=FAIL)
    d.check(FAIL, "the steam rocker selects Steam", True)
    d.pause(1)
    target = num(d.status, "target_temp") or 0
    d.check(WARN, "a steam target is set", target >= 120, f"target {target:.0f} C")
    start, began = temp(d.status), d.now()
    d.wait(f"steam temperature ({target:.0f} C)", lambda s: temp(s) >= target - 5, on_esc=FAIL)
    d.check(WARN, "reaches steam temperature", d.now() - began <= STEAM_HEAT_S,
            f"{start:.0f} to {temp(d.status):.0f} C in {d.now() - began:.0f} s (BENCH: 93 to 154 C in about 2 min)")
    d.pause(10, "watching it hold for 10 s")
    peak = max((temp(s) for s in d.window(began)), default=0.0)
    d.check(WARN, "no big overshoot", peak <= target + 8, f"peak {peak:.1f} C, target {target:.0f} C")


def step_draw(d):
    if d.status.get("mode") != "steam":
        d.note("Not in Steam: skipped.")
        return
    target = num(d.status, "target_temp") or 0
    peak = [temp(d.status)]

    def dropped(s):
        # From the highest reading since the knob opened: the boiler can still be rising when the draw starts.
        peak[0] = max(peak[0], temp(s))
        return temp(s) <= peak[0] - STEAM_DRAW_DROP_C

    with d.opened("steam_open", "Wand over the drip tray: open the STEAM knob and keep it open; I will say when to "
                  "close it.", "steam_close", "Close the STEAM knob now."):
        opened = d.now()
        d.wait(f"the boiler reading to drop {STEAM_DRAW_DROP_C:g} C", dropped)
    d.check(WARN, "the boiler reading sees the steam draw", True,
            f"{peak[0]:.1f} to {temp(d.status):.1f} C after {d.now() - opened:.0f} s")
    closed = d.now()
    d.pause(3)
    low = min([temp(s) for s in d.window(opened)] + [temp(d.status)])
    back = min(target - 2, low + 3)
    d.wait("the heater to recover", lambda s: temp(s) >= back)
    d.check(WARN, "the heater brings the boiler back up", d.now() - closed <= STEAM_RECOVER_S,
            f"{low:.1f} to {temp(d.status):.1f} C in {d.now() - closed:.0f} s")


def step_steam_off(d):
    if d.status.get("mode") != "steam":
        d.note("Not in Steam: skipped.")
        return
    d.act("steam_off", "Flip the STEAM rocker OFF.")
    d.wait("Brew mode", lambda s: s.get("mode") == "brew", on_esc=FAIL)
    if d.check(FAIL, "the steam rocker off goes back to Brew", True):
        d.pause(1)
        target = num(d.status, "target_temp") or 0
        d.check(WARN, "the target is back at brew temperature", target < 110, f"target {target:.0f} C")
        d.note(f"The boiler is at {temp(d.status):.0f} C. It cools to brew temperature by itself in Brew: no flush, and "
               "no shot until it has.")


class Step:
    def __init__(self, name, run, summary):
        self.name, self.run, self.summary = name, run, summary


# The standard drill, in order. Blind shots come before steam: after steam the boiler is too hot for them.
STEPS = [
    Step("wake", step_wake, "From Standby, the brew rocker wakes the machine and starts no shot"),
    Step("heat", step_heat, "Heats to brew temperature"),
    Step("blind", step_blind, "Blind shot: the rocker starts it, pressure builds and stays under the OPV, rocker off "
                              "stops pump and shot"),
    Step("bleed", step_bleed, "Blind shot with the steam knob cracked open: the readings see water leave and the "
                              "pressure come back"),
    Step("steam", step_steam, "The steam rocker selects Steam, the boiler reaches steam temperature without overshoot"),
    Step("draw", step_draw, "A steam draw that the drill ends: the reading sees it, the heater recovers"),
    Step("steam-off", step_steam_off, "The steam rocker off goes back to Brew and the brew target"),
]
# No step after steam pumps water: through a boiler at steam temperature it flashes to steam at the group.


# ---------------------------------------------------------------------------------------------------------------------
# Final checks: also what `--check` runs alone after days of use
# ---------------------------------------------------------------------------------------------------------------------

# (verdict, what it means, pattern) for controller log lines. The names point at the issues whose check they are.
LOG_RULES = [
    (FAIL, "fail-safe stop reported at boot", r"\bstop=(?!none\b)[\w-]+"),
    (FAIL, "task watchdog stop (#174)", r"task-stall"),
    (FAIL, "zero-cross trip (#163)", r"\[ZeroCross\]|Zero-cross lost"),
    (FAIL, "stale pressure stop, error 66 (#164)", r"No pressure reading for \d+ ms"),
    (FAIL, "heater-rise trip (#351)", r"Heater runaway: output"),
    # The line names the error since #312; a log from an older build says "a latched error".
    (FAIL, "output came back on under an error that refuses commands",
     r"Output back on while (a latched error|error \d+ refuses commands)"),
    (WARN, "watchdog reset", r"reset=\S*iwdg"),
    (WARN, "ADC bus recovered (#164)", r"ADC I2C: .*bus recovered|ADC answers again"),
    (WARN, "pressure samples came back after a gap (#164)", r"Pressure samples again"),
]
# Warning lines that are expected and not findings. Builds from before #351 log that the heater-rise check is off.
LOG_EXPECTED = [r"Heater rise check is off"]
ADC_ERRORS = re.compile(r"\bSPS\b.*\berrors=(\d+)")


def scan_log(lines):
    """[(verdict, name, detail)] for a list of controller log lines."""
    findings = []
    for verdict, name, pattern in LOG_RULES:
        hits = [line for line in lines if re.search(pattern, line)]
        if hits:
            findings.append((verdict, name, f"{len(hits)} line(s), last: {hits[-1].strip()}"))
    adc = [int(m.group(1)) for line in lines if (m := ADC_ERRORS.search(line))]
    if adc and any(adc):
        findings.append((WARN, "ADC read errors (#164)",
                         f"{sum(1 for n in adc if n)} of {len(adc)} reports, max {max(adc)}"))
    known = [p for _v, _n, p in LOG_RULES] + LOG_EXPECTED
    other = [line for line in lines if log_level(line) == "E" and not any(re.search(p, line) for p in known)]
    if other:
        findings.append((WARN, "other error lines in the log", f"{len(other)}, last: {other[-1].strip()}"))
    return findings


def shot_problems(samples):
    """What looks wrong in one shot's samples: a pressure that drops to 0 between readings above 2 bar, or one above
    the OPV's limit."""
    problems = []
    values = [(s.get("time_ms", 0), s["pressure"]) for s in samples if "pressure" in s]
    for i, (t, p) in enumerate(values):
        if p == 0 and any(v >= 2 for _t, v in values[:i]) and any(v >= 2 for _t, v in values[i + 1:]):
            problems.append(f"pressure read 0 bar at {t / 1000:.1f} s between readings above 2 bar")
            break
    peak = max((p for _t, p in values), default=0)
    if peak > OPV_LIMIT_BAR:
        problems.append(f"pressure peaked at {peak:.1f} bar")
    return problems


def final_checks(d, shot_ids):
    d.step = "final"
    d.print()
    d.print(d._paint("Final checks", "1"))
    try:
        status = d.source.next_status(1.0) or d.status or d.source.first_status()
    except gm.GmError:
        status = d.status
    if status:
        d.status = status
        d.check(FAIL, "no error on the machine now", not status.get("error"),
                f"error {status.get('error')} {status.get('state_message') or ''}".strip())
        if status.get("warnings"):
            d.record(INFO, "warnings shown", ", ".join(status["warnings"]))
    try:
        got = read_whole_log(d.source)
    except gm.GmError as e:
        got, error = None, e
    else:
        error = None
    if got is None:
        d.record(WARN, "controller log not read", str(error) if error else "this build has no remote log")
    else:
        ring = [line for line in got[0].splitlines() if line.strip()]
        seen = set(ring)
        lines = [line for line in d.log_lines if line not in seen] + ring
        d.log_lines = lines
        findings = scan_log(lines)
        for verdict, name, detail in findings:
            d.record(verdict, name, detail)
        if not any(v in (FAIL, WARN) for v, _n, _d in findings):
            d.record(PASS, "controller log clean", f"{len(lines)} lines{log_span(lines)}: no stop, zero-cross, "
                                                   "error 66, task stall, watchdog reset or ADC error")
    bad = 0
    for shot_id in shot_ids:
        try:
            _header, samples = d.source.shot(shot_id)
        except gm.GmError as e:
            d.record(WARN, f"shot {shot_id} not read", str(e))
            continue
        for problem in shot_problems(samples):
            bad += 1
            d.record(WARN, f"shot {shot_id}", problem)
    if shot_ids and not bad:
        d.record(PASS, "shot graphs", f"{len(shot_ids)} shot(s): no pressure dropout, none above {OPV_LIMIT_BAR:g} bar")


# ---------------------------------------------------------------------------------------------------------------------
# Running it
# ---------------------------------------------------------------------------------------------------------------------

def run_drill(d, steps, keep_shots=False):
    d.print(d._paint("GaggiMate machine drill", "1") + "  (Esc = end this step, q = stop)")
    d.status = d.source.first_status()
    d._take(d.status)
    try:
        d.record(INFO, "boards", json.dumps(d.source.versions()))
    except gm.GmError as e:
        d.record(WARN, "versions not read", str(e))
    d.record(INFO, "profile", f"{d.status.get('profile')} (the shots run it)")
    try:
        d.shots_before = {e["id"] for e in d.source.shots(10)}
    except gm.GmError as e:
        d.shots_before = None  # unknown: the drill cannot tell its own shots from the owner's, and deletes none
        d.record(WARN, "shot index not read at the start", f"{e}; the drill's shots will be kept")
    try:
        got = read_whole_log(d.source)
        if got is None:
            d.has_log = False
        else:
            d.log_lines = [line for line in got[0].splitlines() if line.strip()]
            d.log_next = got[1]
    except gm.GmError:
        pass
    try:
        for step in steps:
            d.step = step.name
            d.print()
            d.print(d._paint(f"== {step.name}: {step.summary}", "1;36"))
            try:
                step.run(d)
            except EndStep as e:
                d.record(e.verdict, "ended with Esc" + (f" while waiting for {e.what}" if e.what else ""))
                stop_running_shot(d)  # raises Quit if the owner gives up on a shot that runs on
    except Quit:
        d.record(INFO, "steps stopped")
        stop_running_shot(d, quit_if_left=False)
    made = []
    if d.shots_before is not None:
        newest_before = max(d.shots_before, default=-1)
        try:
            made = sorted(e["id"] for e in d.source.shots(10) if e["id"] > newest_before)
        except gm.GmError as e:
            d.record(WARN, "shot index not read at the end", f"{e}; the drill's shots are kept")
    final_checks(d, made)
    if made and not keep_shots:
        for shot_id in made:
            try:
                d.source.delete_shot(shot_id)
            except gm.GmError as e:
                d.record(WARN, f"shot {shot_id} not deleted", str(e))
        d.record(INFO, "drill shots deleted from the history", ", ".join(map(str, made)) + " (--keep-shots keeps them)")


def run_check(d, shots):
    d.print(d._paint("GaggiMate check", "1") + f": the error code, the controller log and the last {shots} shots")
    d.status = d.source.first_status()
    try:
        d.record(INFO, "boards", json.dumps(d.source.versions()))
    except gm.GmError as e:
        d.record(WARN, "versions not read", str(e))
    try:
        ids = [e["id"] for e in d.source.shots(shots)]
    except gm.GmError as e:
        d.record(WARN, "shot index not read", str(e))
        ids = []
    final_checks(d, ids)


def summary(d):
    counts = {v: sum(1 for r in d.results if r[1] == v) for v in (PASS, WARN, FAIL)}
    d.print()
    verdict = FAIL if counts[FAIL] else WARN if counts[WARN] else PASS
    color = {PASS: "1;32", WARN: "1;33", FAIL: "1;31"}[verdict]
    d.print(d._paint(f"Result: {verdict}", color) +
            f"  ({counts[PASS]} pass, {counts[WARN]} warn, {counts[FAIL]} fail)")
    for step, v, name, detail in d.results:
        if v in (WARN, FAIL):
            d.print(f"  {v} [{step}] {name}" + (f": {detail}" if detail else ""))
    return verdict


def write_report(d, path, verdict, title):
    with open(path, "w", encoding="utf-8") as f:
        f.write(f"# {title}, {datetime.datetime.now():%Y-%m-%d %H:%M}\n\nResult: **{verdict}**\n\n")
        f.write("| Step | Verdict | Check | Detail |\n|---|---|---|---|\n")
        for step, v, name, detail in d.results:
            f.write(f"| {step} | {v} | {name} | {detail.replace('|', '/')} |\n")


def main(argv=None):
    parser = argparse.ArgumentParser(description="A guided check of the machine that reads it live over Wi-Fi.")
    parser.add_argument("--host", default=gm.DEFAULT_HOST, help="module host (default gaggimate.local or $GM_HOST)")
    parser.add_argument("--steps", help="comma-separated steps to run, in the drill's order (default: all)")
    parser.add_argument("--list", action="store_true", help="list the steps and exit")
    parser.add_argument("--check", action="store_true", help="no drill: check the error, the log and the last shots")
    parser.add_argument("--shots", type=int, default=20, help="with --check: how many recent shots (default 20)")
    parser.add_argument("--keep-shots", action="store_true", help="keep the drill's blind shots in the history")
    parser.add_argument("--no-color", action="store_true")
    args = parser.parse_args(argv)

    if args.list:
        for step in STEPS:
            print(f"{step.name:10} {step.summary}")
        return gm.EXIT_OK
    steps = STEPS
    if args.steps:
        wanted = [s.strip() for s in args.steps.split(",") if s.strip()]
        unknown = [w for w in wanted if w not in {s.name for s in STEPS}]
        if unknown:
            print(f"drill.py: unknown step(s) {', '.join(unknown)}; --list shows them", file=sys.stderr)
            return gm.EXIT_FAIL
        steps = [s for s in STEPS if s.name in wanted]

    if os.name == "nt":
        os.system("")  # turns on the console's colour codes
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    os.makedirs(REPORT_DIR, exist_ok=True)
    stem = os.path.join(REPORT_DIR, datetime.datetime.now().strftime("%Y-%m-%d-%H%M%S") +
                        ("-check" if args.check else "-drill"))
    machine = gm.Machine(args.host)
    readings = None if args.check else open(stem + "-readings.jsonl", "w", encoding="utf-8")
    d = Drill(LiveMachine(machine), Keys(), color=None if not args.no_color else False, readings=readings)
    try:
        if args.check:
            run_check(d, args.shots)
        else:
            run_drill(d, steps, keep_shots=args.keep_shots)
    except gm.GmError as e:
        d.print(f"drill.py: {e}")
        if e.status == gm.EXIT_UNREACHABLE and not d.results:
            return gm.EXIT_UNREACHABLE
        d.record(FAIL, "lost the machine", str(e))
    except KeyboardInterrupt:
        d.record(INFO, "interrupted (Ctrl+C)")
    finally:
        machine.close()
        if readings:
            readings.close()
    verdict = summary(d)
    write_report(d, stem + ".md", verdict, "GaggiMate check" if args.check else "GaggiMate drill")
    if d.log_lines:
        with open(stem + "-controller.log", "w", encoding="utf-8") as f:
            f.write("\n".join(d.log_lines) + "\n")
    d.print(f"Report: {stem}.md")
    return gm.EXIT_FAIL if verdict == FAIL else gm.EXIT_OK


if __name__ == "__main__":
    sys.exit(main())
