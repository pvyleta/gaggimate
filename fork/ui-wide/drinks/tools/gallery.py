"""Pictures of every drinks UI screen and state, taken from the wide display's simulator, on one page.

    python3 fork/ui-wide/drinks/tools/gallery.py [--no-build] [--only STEP]

Runs on Linux or in WSL, from a checkout with its web UI built (scripts/build_webui.sh). It builds display-sim-wide with
the module's virtual scale, drives it through the screens and writes to out/drinks-gallery: index.html,
with the pictures in it, one PNG a screen, and all.png with every screen on one sheet. It exits non-zero when a screen
could not be reached or two pictures are the same, and the page marks what is missing.

The simulator's port is fixed, so the steps run side by side only where each simulator can have a network of its own
(unshare -rn); elsewhere they run one after another, in about 7 minutes instead of 2.

A new screen needs a line in SCREENS and a snap() with its id in the step that reaches it. A code such as D3 is how people
name a screen: give a new one the next free number of its section, and never reuse one.
"""

import argparse
import base64
import fcntl
import hashlib
import html
import io
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "fork", "scripts", "sim_tests"))
sys.path.insert(0, os.path.join(ROOT, "fork", "scripts", "bench"))
ENV = "display-sim-wide"
os.environ["GM_SIM_ENV"] = ENV
BUILD_DIR = os.path.join(ROOT, ".pio", "build-drinks-gallery")  # its flags differ from the tests' build
PROGRAM = os.path.join(BUILD_DIR, ENV, "program")
BUILT_FROM = os.path.join(BUILD_DIR, "built-from.txt")
import gm  # noqa: E402
import run_suite  # noqa: E402

SECTIONS = {
    "A": "Start and standby",
    "B": "Faults",
    "C": "Warming up",
    "D": "Drinks",
    "E": "Brew screen",
    "F": "Questions before a shot",
    "G": "Shot",
    "H": "Steam, water, grind",
    "I": "Cleaning",
    "J": "Hot boiler",
    "K": "Info",
}

# code, id, title, how to get there
SCREENS = [
    ("A1", "welcome-ap", "Welcome, own network", "First start, no Wi-Fi set"),
    ("A2", "welcome", "Welcome, on Wi-Fi", "First start, Wi-Fi set"),
    ("A3", "standby", "Standby", "Sheet"),
    ("A4", "standby-12h", "Standby, 12-hour clock", "12-hour clock in the settings"),
    ("A8", "idle-clock", "Clock while on", "In brew, 10 minutes without a touch"),
    ("A7", "start-update", "Start", "Switched on; the line says Starting unless the controller is updated"),
    ("A6", "autotuning", "Autotune", "Autotune runs"),
    ("B1", "fault-controller", "No controller", "The controller does not answer"),
    ("B2", "fault-pump", "Pump fault", "Error 64"),
    ("B3", "fault-boiler", "Boiler not heating", "Error 65"),
    ("B4", "fault-temperature", "Temperature fault", "Error 4"),
    ("B5", "fault-pressure", "Pressure sensor fault", "Error 66"),
    ("B6", "fault-other", "Any other fault", "An error without its own text"),
    ("C1", "warm-cold", "Cold", "Switched on"),
    ("C2", "warm-rising", "Heating", "Time left after 30 s"),
    ("C3", "warm-drinks", "Drinks while heating", "Tap; back to the number after 1 min"),
    ("C4", "warm-boost", "Boost", "Boost warm-up on"),
    ("C5", "warm-coast", "Cooling after the boost", "Boost over, boiler above the target"),
    ("D1", "home", "Drinks", "Boiler at the target"),
    ("D2", "home-scrolled", "Drinks, scrolled", "Swipe left"),
    ("D3", "home-group", "Group still warming", "Countdown in the status bar, green: a shot is possible"),
    ("D4", "sheet", "Sheet", "Swipe down"),
    ("D6", "sheet-scrolled", "Sheet, scrolled", "Swipe left on the sheet"),
    ("D5", "home-group-wait", "No shot yet, group warming", "Countdown in amber: the boiler is off its target"),
    ("E1", "brew", "Ready", "Tap a drink"),
    ("E2", "brew-plan", "Profile graph", "Tap the brew screen"),
    ("E3", "brew-grind", "Drink that grinds first", "Tap a drink with Grind on"),
    ("E4", "brew-group", "Group still warming", "Start asks first (F1)"),
    ("E5", "brew-held", "Start held", "During the boost"),
    ("F1", "ask-group", "Group not warm", "Start, or the brew switch"),
    ("F2", "ask-target", "Boiler off its target", "Start, or the brew switch"),
    ("F3", "ask-warning", "A warning set to Error", "Start, or the brew switch"),
    ("G1", "shot-start", "Shot, start", "Start"),
    ("G2", "shot-middle", "Shot, middle", ""),
    ("G3", "shot-end", "Shot, near the end", ""),
    ("G4", "summary", "Summary", "30 s, then the drinks"),
    ("G5", "graph", "Shot graph", "Graph on the summary"),
    ("G6", "summary-steam", "Summary of a steam drink stopped by hand", "Steam in Graph's place"),
    ("G7", "drink-grinding", "Drink grinding", "Start on a drink that grinds first"),
    ("H1", "steam-heating", "Steam, heating", "Sheet, or after a steam drink"),
    ("H2", "steam-ready", "Steam, ready", ""),
    ("H3", "water", "Water", "Sheet"),
    ("H4", "water-running", "Water, running", "Start"),
    ("H7", "water-poured", "Water, stopped", "Stop"),
    ("H5", "grind", "Grind", "Sheet, with a grinder set up"),
    ("H6", "grind-running", "Grind, running", "Start"),
    ("I1", "flush", "Flush", "Sheet"),
    ("I2", "descale-ask", "Descale question", "Sheet"),
    ("I3", "descale", "Descale", "Start on the question"),
    ("I4", "backflush", "Backflush", "Start on the question"),
    ("I5", "descale-soak", "Descale, a soak", "Between two portions"),
    ("I6", "descale-rinse-ask", "Rinse question", "The descaler through"),
    ("I7", "descale-done-ask", "Rinse done", "Continue, the rinse through"),
    ("I8", "backflush-ask", "Backflush question", "Sheet"),
    ("I9", "tool-calibration", "Pump calibration", "Started on the web page"),
    ("I10", "tool-tube-fill", "Tube fill", "Started on the web page"),
    ("J1", "hot-number", "Too hot", "Boiler above the limit"),
    ("J2", "hot-brew", "Brew screen, too hot", "Start cools"),
    ("J3", "hot-brew-tank", "Brew screen, too hot, tank low", "No cooling"),
    ("J4", "cool-ask", "Cool question", "Cool on the brew screen"),
    ("J5", "cooling", "Cooling", "Cool on the question"),
    ("J6", "cooled", "Cooled", "Target reached"),
    ("J7", "cool-stopped", "Cooling stopped", "Stop while cooling"),
    ("J8", "cool-stalled", "Not cooling", "Boiler does not fall for 40 s"),
    ("J9", "cool-timeout", "Not cool yet", "3 min over, target not reached"),
    ("J10", "cool-tank", "Tank low while cooling", "Tank runs low"),
    ("J11", "tool-cooling", "Cooling from the web page", "Cool the boiler on the web page"),
    ("K1", "info", "Info", "Wi-Fi on the sheet"),
]
# What the simulator cannot show, with where it would be.
UNREACHABLE = [
    ("Updating", "A5: standby while the web updates the display or the controller; the simulator's update ends at once."),
    ("Versions don't match", "Fault screen like B1; the simulator's controller always has the display's version."),
    ("Grind by weight", "H6 and G7 in grams; needs a scale that weighs the grind."),
]

DRINKS = [
    {"id": "g-esp", "name": "Espresso", "weight": 36},
    {"id": "g-cap", "name": "Cappuccino", "weight": 36, "after": "steam"},
    {"id": "g-lun", "name": "Lungo", "weight": 60},
    {"id": "g-gri", "name": "Fresh ground espresso", "weight": 36, "grind": True},
    {"id": "g-lat", "name": "Latte", "weight": 40, "icon": "latte", "after": "steam"},
]
COLUMN = {d["id"]: 67 + 134 * i for i, d in enumerate(DRINKS)}
ACTION = (469, 104)  # Start, Stop, Graph, Steam
NO, YES, OK = (178, 186), (358, 186), (268, 186)
SHEET = ("standby", "flush", "steam", "water", "grind", "backflush", "descale", "wifi")  # five in view, then the rest


class Gallery:
    def __init__(self, folder):
        self.folder = folder
        self.problems = []
        self.m = None

    # --- the simulator --------------------------------------------------------------------------------------------------

    def connect(self):
        self.m = gm.Machine(f"127.0.0.1:{run_suite.PORT}", timeout=10)

    def post(self, path, form=None):
        status, _headers, body = self.m.http("POST", path, form=form or {})
        if status != 200:
            raise RuntimeError(f"POST {path}: {status} {body[:200]!r}")
        return body

    def settings(self, **values):
        self.post("/api/settings", values)
        time.sleep(0.3)

    def request(self, tp, fields=None):
        reply = self.m.request(tp, fields or {}, timeout=10)
        if reply.get("error"):
            raise RuntimeError(f"{tp}: {reply['error']}")
        return reply

    def wait(self, *conditions, timeout=10):
        met, status = self.m.wait_for([gm.parse_condition(c) for c in conditions], timeout)
        if not met:
            raise RuntimeError(f"{' and '.join(conditions)} did not hold within {timeout} s; status {status}")

    def mode(self, name):
        gm.set_mode(self.m, name)
        time.sleep(1.2)

    def boiler(self, temp, hold=True):
        self.post(f"/sim/boiler?temp={temp}&hold={int(hold)}")

    def group(self, query):
        self.post(f"/sim/group?{query}")

    def tap(self, x, y, settle=1.0):
        self.post(f"/sim/tap?x={x}&y={y}")
        time.sleep(settle)

    def swipe(self, x, y, tox, toy, settle=1.3):
        self.post(f"/sim/tap?x={x}&y={y}&tox={tox}&toy={toy}")
        time.sleep(settle)

    def snap(self, name):
        if name not in {s[1] for s in SCREENS}:
            raise RuntimeError(f"{name} is not in SCREENS")
        picture = Image.open(io.BytesIO(self.post("/sim/screenshot"))).convert("RGB")
        picture.save(os.path.join(self.folder, f"{name}.png"))
        print(f"  {name}", flush=True)

    # --- ways to a known state --------------------------------------------------------------------------------------------

    def rest(self):
        """Standby, a boiler left at 93 C, nothing running, asking or overridden."""
        self.m.send({"tp": "req:brew:confirm:cancel"})
        self.m.send({"tp": "req:process:deactivate"})
        self.m.send({"tp": "req:process:clear"})
        self.post("/sim/controller/error?code=0")
        self.group("state=warm")
        self.boiler(93)
        self.settings(warnFlush=0, warnTemperature=0, warnWaterLevel=0, **TANK_FULL)
        gm.set_mode(self.m, "standby")
        time.sleep(1.0)

    def home(self):
        """The drinks, warm."""
        self.rest()
        self.request("req:drinks:select", {"id": DRINKS[0]["id"]})
        self.mode("brew")
        time.sleep(1.5)

    def brew_screen(self, drink="g-esp"):
        self.home()
        self.tap(COLUMN[drink], 104, 1.8)

    def sheet(self, action=None):
        self.swipe(268, 40, 268, 220)
        if action:
            self.sheet_button(action)

    def sheet_button(self, action):
        index = SHEET.index(action)
        if index >= 5:
            self.scroll_sheet()
            index -= 3
        self.tap(53 + 107 * index, 104, 1.5)

    def scroll_sheet(self):
        for _ in range(2):  # to its end, however far one swipe throws it
            self.swipe(480, 100, 60, 100, 1.8)

    # --- the screens, in the order that costs least ------------------------------------------------------------------------

    def start_update(self):
        self.wait("state==updating", timeout=30)  # the simulator updates its stand-in controller at start
        time.sleep(0.5)
        self.snap("start-update")

    def standby(self):
        self.rest()
        self.snap("standby")
        self.settings(clock24hFormat="false")
        time.sleep(6)  # the clock's text follows a few seconds later
        self.snap("standby-12h")
        self.settings(clock24hFormat="true")
        self.home()
        self.post("/sim/clock?after=1")
        time.sleep(3)
        self.snap("idle-clock")
        self.post("/sim/clock?after=0")

    def welcome(self, name):
        time.sleep(8)  # past the controller's update
        self.snap(name)

    def faults(self):
        self.rest()
        for code, name in ((64, "pump"), (65, "boiler"), (4, "temperature"), (66, "pressure"), (99, "other")):
            self.post(f"/sim/controller/error?code={code}")
            time.sleep(1.2)
            self.snap(f"fault-{name}")
            self.post("/sim/controller/error?code=0")
            time.sleep(0.5)
        self.post("/sim/controller/restart?down=3000")
        time.sleep(1.5)
        self.snap("fault-controller")
        time.sleep(4)
        self.wait("state==ready", timeout=30)

    def warming(self):
        self.rest()
        self.group("state=unknown")
        self.boiler(24)
        time.sleep(0.5)
        self.mode("brew")
        self.snap("warm-cold")
        self.rest()
        self.group("state=unknown")
        self.boiler(55)
        time.sleep(0.5)
        self.mode("brew")
        time.sleep(15)
        self.boiler(62)
        time.sleep(17)  # the rise is measured over 30 s
        self.snap("warm-rising")
        self.tap(268, 120)
        self.snap("warm-drinks")

    def boost(self):
        # The real warm-up: only it holds the module's own check for a boiler above the limit.
        self.rest()
        self.group("state=off")
        self.settings(groupWarmup="true")
        try:
            self.boiler(24)
            time.sleep(0.5)
            self.mode("brew")
            self.boiler(108)
            time.sleep(1.5)
            self.snap("warm-boost")
            # The mock reports no heater duty, so its boost never ends: the screen is told that it has.
            self.group("state=warming&held=1&warm=230")
            self.boiler(104)
            time.sleep(1.5)
            self.snap("warm-coast")
        finally:
            self.settings(groupWarmup="false")

    def drinks(self):
        self.home()
        self.snap("home")
        self.swipe(400, 104, 60, 104, 2.0)
        self.snap("home-scrolled")
        self.swipe(60, 104, 400, 104, 2.0)
        self.group("state=warming&warm=230&temp=86.4")
        time.sleep(1)
        self.snap("home-group")
        self.boiler(85)
        time.sleep(2)
        self.snap("home-group-wait")
        self.boiler(93)
        self.group("state=warm")
        self.sheet()
        self.snap("sheet")
        self.scroll_sheet()
        self.snap("sheet-scrolled")
        self.sheet_button("descale")
        self.snap("descale-ask")
        self.tap(*NO)
        self.sheet("wifi")
        self.snap("info")
        self.tap(268, 212)

    def brew_screens(self):
        self.brew_screen()
        self.snap("brew")
        self.tap(268, 60)
        self.snap("brew-plan")
        self.tap(268, 60)
        self.group("state=warming&warm=230&temp=86.4")
        time.sleep(1)
        self.snap("brew-group")
        self.tap(*ACTION)
        self.snap("ask-group")
        self.tap(*NO)
        self.group("state=warming&held=1&boost=90")
        time.sleep(1)
        self.snap("brew-held")
        self.brew_screen("g-gri")
        self.snap("brew-grind")
        self.tap(*ACTION, 3.0)
        self.snap("drink-grinding")
        self.tap(*ACTION)

    def questions(self):
        self.brew_screen()
        self.settings(warnTemperature=1)
        self.boiler(97)
        time.sleep(1.5)
        self.tap(*ACTION)
        self.snap("ask-target")
        self.rest()
        self.home()
        self.settings(warnWaterLevel=2, **TANK_LOW)
        time.sleep(2)
        self.tap(COLUMN["g-esp"], 104, 1.8)
        self.tap(*ACTION)
        self.snap("ask-warning")

    def shot(self):
        self.brew_screen()
        self.tap(*ACTION, 0)
        self.wait("process.active==true")
        begun = time.monotonic()
        for name, at in (("shot-start", 4), ("shot-middle", 15), ("shot-end", 25)):
            time.sleep(max(0.0, begun + at - time.monotonic()))
            self.wait("process.active==true")
            self.snap(name)
        self.wait("process.active==false", timeout=90)
        time.sleep(1.5)
        self.snap("summary")
        self.tap(*ACTION)
        self.snap("graph")

    def steam(self):
        self.brew_screen("g-cap")
        self.tap(*ACTION, 0)
        self.wait("process.active==true")
        time.sleep(12)  # longer than a mistaken start
        self.tap(*ACTION, 2.0)
        self.snap("summary-steam")
        self.boiler(120)
        self.tap(*ACTION, 6.0)  # the summary stays for 5 s
        self.wait("mode==steam")
        self.snap("steam-heating")
        self.boiler(153)
        time.sleep(1.5)
        self.snap("steam-ready")

    def water_and_grind(self):
        self.home()
        for mode in ("water", "grind"):
            self.sheet(mode)
            self.wait(f"mode=={mode}")
            self.snap(mode)
            self.tap(*ACTION, 2.5)
            self.snap(f"{mode}-running")
            self.tap(*ACTION)
            if mode == "water":
                time.sleep(1)
                self.snap("water-poured")
            self.swipe(268, 200, 268, 30)
            self.wait("mode==brew")

    def cleaning(self):
        self.home()
        self.sheet("flush")
        self.wait("process.active==true")
        time.sleep(0.5)
        self.snap("flush")
        self.wait("process.active==false", timeout=20)
        self.home()
        # A small tank and short soaks: the whole program, both questions included, in about three minutes.
        tank = json.loads(self.m.http("GET", "/api/settings")[2])["tankSize"]
        self.settings(tankSize=500)
        self.post("/sim/descale?soak=6")
        self.sheet("descale")
        self.tap(*YES, 20.0)
        self.wait("process.active==true")
        self.snap("descale")
        self.wait("process.stage==infusion", timeout=90)
        time.sleep(2)
        self.snap("descale-soak")
        self.wait("process.active==false", timeout=90)
        time.sleep(2.5)
        self.snap("descale-rinse-ask")
        self.tap(*YES)
        self.wait("process.active==true")
        self.wait("process.active==false", timeout=150)
        time.sleep(2.5)
        self.snap("descale-done-ask")
        self.tap(*NO)
        self.post("/sim/descale?soak=0")
        self.settings(tankSize=tank)
        self.home()
        self.sheet("backflush")
        self.snap("backflush-ask")
        self.tap(*YES)
        self.wait("process.active==true")
        time.sleep(14)
        self.snap("backflush")

    def pump_tools(self):
        """The web UI's pump tools: each runs a profile of its own (web/src/utils/toolProfile.js)."""
        before = self.m.status()["profile_id"]
        for tool, utility, name in (("pump-flow-calibration-run", False, "tool-calibration"),
                                    ("tube-fill", True, "tool-tube-fill")):
            self.home()
            self.request("req:profiles:save", {"profile": {
                "id": tool, "label": tool, "type": "pro", "temperature": 20, "utility": utility,
                "phases": [{"name": "Run", "phase": "brew", "valve": 0, "duration": 90, "temperature": 0,
                            "transition": {"type": "instant", "duration": 0, "adaptive": True},
                            "pump": {"target": "pressure", "pressure": 1, "flow": 0}}]}})
            self.request("req:profiles:select", {"id": tool})
            self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
            self.wait("process.active==true")
            time.sleep(8)
            self.snap(name)
            self.rest()
            self.request("req:profiles:select", {"id": before})
            self.request("req:profiles:delete", {"id": tool})
        self.home()
        self.m.send({"tp": "req:cool:cold"})  # the Calibration page's, which the module runs
        self.wait("other.bg.c==2")
        time.sleep(8)
        self.snap("tool-cooling")
        self.rest()

    def hot_brew_screen(self):
        self.home()
        self.boiler(125)
        time.sleep(1.5)
        self.tap(268, 120)
        self.tap(COLUMN["g-esp"], 104, 1.8)

    def start_cooling(self):
        self.hot_brew_screen()
        self.tap(*ACTION)
        self.tap(*YES)
        self.wait("process.active==true")

    def hot_boiler(self):
        self.home()
        for temp in (125, 124.2, 123.4, 122.6):  # falling, for the time left
            self.boiler(temp)
            time.sleep(1.6)
        self.snap("hot-number")
        self.hot_brew_screen()
        self.snap("hot-brew")
        self.settings(**TANK_LOW)
        time.sleep(2)
        self.snap("hot-brew-tank")
        self.settings(**TANK_FULL)
        time.sleep(2)
        self.tap(*ACTION)
        self.snap("cool-ask")
        self.tap(*YES)
        self.wait("process.active==true")
        for temp in (120, 115, 110):
            self.boiler(temp)
            time.sleep(1.2)
        self.snap("cooling")
        self.boiler(93)
        self.wait("process.active==false", timeout=10)
        time.sleep(1.5)
        self.snap("cooled")
        self.tap(*OK)
        self.start_cooling()
        self.tap(*ACTION, 1.5)
        self.snap("cool-stopped")
        self.tap(*OK)
        self.start_cooling()
        self.settings(**TANK_LOW)
        self.wait("process.active==false", timeout=10)
        time.sleep(1.5)
        self.snap("cool-tank")
        self.tap(*OK)

    def hot_boiler_slow(self):
        self.start_cooling()
        self.wait("process.active==false", timeout=40)
        time.sleep(1.5)
        self.snap("cool-stalled")
        self.tap(*OK)
        self.start_cooling()
        for step in range(1, 14):
            time.sleep(12)
            self.boiler(125 - 2 * step)
        self.wait("process.active==false", timeout=60)
        time.sleep(1.5)
        self.snap("cool-timeout")
        self.tap(*OK)

    def autotune(self):
        self.rest()
        self.m.send({"tp": "req:autotune-start", "time": 30, "samples": 4, "wattage": 1370})
        time.sleep(0.9)
        self.snap("autotuning")
        self.wait("state==ready", timeout=20)

    def step(self, function, *arguments):
        """One step; what goes wrong in it leaves its remaining pictures missing and the next step starts afresh."""
        print(function.__name__, flush=True)
        try:
            function(*arguments)
        except (RuntimeError, OSError, gm.GmError, StopIteration) as e:
            self.problems.append(f"{function.__name__}: {type(e).__name__} {e}")
            print(f"  FAILED: {e}", file=sys.stderr, flush=True)


TANK_FULL = {"emptyTankDistance": 200, "fullTankDistance": 50}  # the simulated tank reads 40 mm
TANK_LOW = {"emptyTankDistance": 30, "fullTankDistance": 10}


def build():
    environment = dict(os.environ, PLATFORMIO_BUILD_FLAGS="-DNIGHTLY_BUILD", PLATFORMIO_BUILD_DIR=BUILD_DIR)
    subprocess.run([sys.executable, "scripts/generate_machine_profile_schema.py"], cwd=ROOT, check=True)
    subprocess.run([sys.executable, "-m", "platformio", "run", "-s", "-e", ENV], cwd=ROOT, env=environment, check=True)
    with open(BUILT_FROM, "w", encoding="utf-8") as f:
        f.write(checkout_state())


def started(gallery, use, settings=None, arguments=()):
    """Runs use(process) against a simulator started on an empty state."""
    if run_suite.port_answers():
        raise RuntimeError(f"port {run_suite.PORT} is taken; stop that simulator first")
    scratch = tempfile.mkdtemp(prefix="gm-gallery-")
    try:
        process = run_suite.start_simulator(PROGRAM, scratch, os.path.join(scratch, "sim.log"), 60, settings, arguments=arguments)
        try:
            gallery.connect()
            use(process)
            gallery.m.close()
        finally:
            run_suite.stop(process)
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


def run_group(gallery, steps):
    def use(process):
        if "start_update" in steps:
            gallery.step(gallery.start_update)
        run_suite.wait_for_update_at_start(process, 120)
        with open(os.path.join(ROOT, "data", "p", "9bar.json"), encoding="utf-8") as f:
            profile = dict(json.load(f), id="g-9bar")
        gallery.request("req:profiles:save", {"profile": profile})
        rev = gallery.request("req:drinks:list")["rev"]
        gallery.request("req:drinks:save", {"drinks": [dict(d, profile="g-9bar") for d in DRINKS], "rev": rev})
        for name in steps:
            if name not in ("start_update", "welcome"):
                gallery.step(getattr(gallery, name))

    if steps != ["welcome"]:
        # setup_ok: past the first start's welcome, which would cover standby.
        started(gallery, use, {"setup_ok": "1"})
    if "welcome" in steps:
        started(gallery, lambda _process: gallery.step(gallery.welcome, "welcome"))
        started(gallery, lambda _process: gallery.step(gallery.welcome, "welcome-ap"), arguments=["--ap"])


# Each group runs in a simulator of its own, about as long as the others.
GROUPS = [
    ["start_update", "standby", "faults", "warming", "boost"],
    ["drinks", "brew_screens", "questions", "autotune"],
    ["shot", "steam"],
    ["water_and_grind", "cleaning", "hot_boiler"],
    ["hot_boiler_slow", "pump_tools", "welcome"],
]


def loopback_up():
    """A new network namespace has its loopback down."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        siocgifflags, siocsifflags, iff_up = 0x8913, 0x8914, 0x1
        flags = struct.unpack("16sh", fcntl.ioctl(s, siocgifflags, struct.pack("16sh", b"lo", 0)))[1]
        fcntl.ioctl(s, siocsifflags, struct.pack("16sh", b"lo", flags | iff_up))


def worker(folder, index, own_network):
    if own_network:
        loopback_up()
    gallery = Gallery(folder)
    try:
        run_group(gallery, GROUPS[index])
    except (RuntimeError, OSError, gm.GmError) as e:
        gallery.problems.append(f"{', '.join(GROUPS[index])}: {type(e).__name__} {e}")
    for problem in gallery.problems:
        print(f"PROBLEM: {problem}", flush=True)
    return 1 if gallery.problems else 0


def take(folder, groups):
    """Every group's pictures; returns how many groups had a problem."""
    apart = shutil.which("unshare") is not None
    if apart:
        apart = subprocess.run(["unshare", "-rn", "true"], capture_output=True, check=False).returncode == 0
    running, failed = [], 0
    for index in groups:
        command = [sys.executable, os.path.abspath(__file__), "--worker", str(index)]
        if apart:
            command = ["unshare", "-rn", *command, "--own-network"]
        running.append(subprocess.Popen(command))
        if not apart:
            failed += running.pop().wait() != 0
    return failed + sum(p.wait() != 0 for p in running)


def git(*arguments):
    done = subprocess.run(["git", "-C", ROOT, *arguments], capture_output=True, text=True, check=False)
    return done.stdout.strip()


def checkout_state():
    changed = " with local changes" if git("status", "--porcelain", "--untracked-files=no") else ""
    return f"{git('rev-parse', '--short=8', 'HEAD') or 'unknown commit'}{changed}"


def built_from(partly):
    """What the simulator was built from, which with --no-build may be older than the checkout."""
    commit = "unknown commit"
    if os.path.exists(BUILT_FROM):
        with open(BUILT_FROM, encoding="utf-8") as f:
            commit = f.read()
    return f"{commit}, {time.strftime('%Y-%m-%d %H:%M %Z')}{', some pictures from an earlier run' if partly else ''}"


def write_page(folder, stamp):
    def figure(code, name, title, how):
        inside = '<p class="missing">No picture: the script did not reach it.</p>'
        path = os.path.join(folder, f"{name}.png")
        if os.path.exists(path):
            with open(path, "rb") as f:
                data = base64.b64encode(f.read()).decode()
            inside = f'<img src="data:image/png;base64,{data}" width="536" height="240" alt="{html.escape(title)}">'
        return (f'<figure id="{code}">{inside}<figcaption><b>{code}</b> <strong>{html.escape(title)}</strong>'
                f'<span>{html.escape(how)}</span></figcaption></figure>')

    sections = "\n".join(
        f'<section id="{letter}"><h2>{name}</h2><div class="grid">'
        + "\n".join(figure(*s) for s in SCREENS if s[0][0] == letter) + "</div></section>"
        for letter, name in SECTIONS.items())
    links = "".join(f'<a href="#{letter}">{html.escape(name)}</a>' for letter, name in SECTIONS.items())
    missing = "".join(f"<li><strong>{html.escape(t)}</strong> {html.escape(w)}</li>" for t, w in UNREACHABLE)
    with open(os.path.join(HERE, "gallery.html"), encoding="utf-8") as f:
        page = f.read()
    for key, value in (("COUNT", str(len(SCREENS))), ("STAMP", html.escape(stamp)), ("LINKS", links),
                       ("SECTIONS", sections), ("MISSING", missing)):
        page = page.replace(f"<!--{key}-->", value)
    with open(os.path.join(folder, "index.html"), "w", encoding="utf-8") as f:
        f.write(page)


def write_sheet(folder, stamp):
    """Every screen on one picture, three across."""
    font, small = ImageFont.load_default(18), ImageFont.load_default(14)
    width, height, gap, across = 536, 240, 20, 3
    rows = []
    for letter, name in SECTIONS.items():
        shown = [s for s in SCREENS if s[0][0] == letter]
        rows += [(name if i == 0 else None, shown[i:i + across]) for i in range(0, len(shown), across)]
    tall = 50 + sum((40 if name else 0) + height + 44 for name, _ in rows)
    sheet = Image.new("RGB", (gap + across * (width + gap), tall), (238, 233, 226))
    draw = ImageDraw.Draw(sheet)
    draw.text((gap, 16), f"Drinks UI, {len(SCREENS)} screens, {stamp}", (40, 30, 24), small)
    y = 50
    for name, row in rows:
        if name:
            draw.text((gap, y + 8), name, (40, 30, 24), font)
            y += 40
        for i, (code, screen, title, _how) in enumerate(row):
            x = gap + i * (width + gap)
            path = os.path.join(folder, f"{screen}.png")
            if os.path.exists(path):
                sheet.paste(Image.open(path), (x, y))
            else:
                draw.rectangle((x, y, x + width, y + height), outline=(160, 60, 40))
            draw.text((x, y + height + 6), f"{code}  {title}", (40, 30, 24), small)
        y += height + 44
    sheet.save(os.path.join(folder, "all.png"))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--no-build", action="store_true", help="use the simulator as it was last built")
    parser.add_argument("--only", action="append", default=[], metavar="STEP", choices=[n for g in GROUPS for n in g],
                        help="only the group of steps this one is in; the other pictures stay as they are")
    parser.add_argument("--worker", type=int, help=argparse.SUPPRESS)
    parser.add_argument("--own-network", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    folder = os.path.join(ROOT, "out", "drinks-gallery")
    if args.worker is not None:
        return worker(folder, args.worker, args.own_network)
    os.makedirs(folder, exist_ok=True)
    if not args.no_build:
        build()
    if not args.only:
        for _code, name, _title, _how in SCREENS:  # nothing old may pass for new
            if os.path.exists(os.path.join(folder, f"{name}.png")):
                os.remove(os.path.join(folder, f"{name}.png"))
    stamp = built_from(bool(args.only))
    failed = take(folder, [i for i, g in enumerate(GROUPS) if not args.only or set(args.only) & set(g)])

    if failed and args.only:
        # The failed step's old pictures are still there and would pass for new ones.
        print("PROBLEM: the steps failed; index.html and all.png are left as they were")
        return 1

    problems, seen = [], {}
    for code, name, _title, _how in SCREENS:
        path = os.path.join(folder, f"{name}.png")
        if not os.path.exists(path):
            problems.append(f"{code} {name}: no picture")
            continue
        with Image.open(path) as picture:
            twin = seen.setdefault(hashlib.sha256(picture.tobytes()).hexdigest(), name)
        if twin != name:
            problems.append(f"{code} {name} is the same picture as {twin}")
    write_page(folder, stamp)
    write_sheet(folder, stamp)
    for problem in problems:
        print(f"PROBLEM: {problem}")
    print(f"{len(SCREENS)} screens, {len(problems)} missing or alike: {os.path.join(folder, 'index.html')}")
    return 1 if failed or problems else 0


if __name__ == "__main__":
    sys.exit(main())
