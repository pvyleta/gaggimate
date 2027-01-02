#!/usr/bin/env python3
"""The test bench: upstream's controller firmware with a simulated machine on an ESP32-S3-Zero N8R8, and upstream's
headless display firmware on the N16R8 module, talking over Bluetooth. README.md has the steps.

    python fork/testbench/bench.py build [--ref REF | --pr N]
    python fork/testbench/bench.py flash --controller COM5 --display COM3
    python fork/testbench/bench.py prepare
    python fork/testbench/bench.py run --controller COM5 [--display COM3] [scenario...]
"""
import argparse
import json
import os
import pathlib
import re
import subprocess
import sys
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(HERE.parent / "scripts" / "bench"))
import gm  # noqa: E402

UPSTREAM = "https://github.com/jniebuhr/gaggimate"
HOSTS = ["gaggimate-bench.local", "gaggimate.local", "gaggimate-2.local"]
CONTROLLER_ENV, DISPLAY_ENV = "testbench-controller", "display-headless"

# The owner's machine, which the simulated one is fitted to (Plant.h). Home Assistant and HomeKit stay off: the bench must
# not pass for the real machine there.
SETTINGS = {
    "mdnsName": "gaggimate-bench", "homeAssistant": "0", "homekit": "0", "temperatureOffset": "6", "pressureScaling": "16",
    "pressureOffset": "0", "pumpModelCoeffs": "5.454,2.906", "pid": "33.347,0.417,158.154,0.735", "boilerFillActive": "0",
    "startupMode": "standby", "targetSteamTemp": "150", "targetWaterTemp": "80",
}


class BenchError(Exception):
    pass


# ---------------------------------------------------------------------------------------------------------------------
# Build and flash
# ---------------------------------------------------------------------------------------------------------------------

def call(command, cwd, **extra):
    print("+", " ".join(map(str, command)), flush=True)
    subprocess.run(command, cwd=cwd, check=True, **extra)


def checkout_dir(args):
    return pathlib.Path(args.checkout or REPO.parent / "gm-testbench").resolve()


def platformio(checkout, *arguments):
    call([sys.executable, "-m", "platformio", "run", "-c", HERE / "platformio.ini", *arguments], checkout,
         env={**os.environ, "GM_TESTBENCH_DIR": HERE.as_posix()})


def cmd_build(args):
    checkout = checkout_dir(args)
    # A pull request is built as GitHub merges it into upstream's master; older branches alone no longer build.
    ref = f"refs/pull/{args.pr}/merge" if args.pr else args.ref
    call(["git", "fetch", "--no-tags", UPSTREAM, ref], REPO)
    if checkout.exists():
        changed = subprocess.run(["git", "status", "--porcelain"], cwd=checkout, capture_output=True, text=True, check=True)
        if changed.stdout.strip():
            raise BenchError(f"{checkout} has changes of its own:\n{changed.stdout}")
        commit = subprocess.run(["git", "rev-parse", "FETCH_HEAD"], cwd=REPO, capture_output=True, text=True, check=True)
        call(["git", "checkout", "--detach", commit.stdout.strip()], checkout)
    else:
        call(["git", "worktree", "add", "--detach", checkout, "FETCH_HEAD"], REPO)
    call(["git", "log", "-1", "--format=%h %s"], checkout)
    if args.only != "controller":
        call(["bash", "scripts/build_webui.sh"], checkout)
        platformio(checkout, "-e", DISPLAY_ENV)
    if args.only != "display":
        platformio(checkout, "-e", CONTROLLER_ENV)


def cmd_flash(args):
    if not args.controller and not args.display:
        raise BenchError("name a port: --controller, --display or both (ports lists them)")
    for port, env in ((args.controller, CONTROLLER_ENV), (args.display, DISPLAY_ENV)):
        if port:
            platformio(checkout_dir(args), "-e", env, "-t", "nobuild", "-t", "upload", "--upload-port", port)


def cmd_ports(_args):
    from serial.tools import list_ports

    for port in list_ports.comports():
        native = " (ESP32-S3's own USB)" if port.vid == 0x303A else ""
        print(f"{port.device}: {port.description}{native}")


# ---------------------------------------------------------------------------------------------------------------------
# The two boards
# ---------------------------------------------------------------------------------------------------------------------

REPORT = re.compile(r"@bench (\{[^{}]*\})")
ANSWER = re.compile(r"@(ok|bad) (.*)")


class Simulated:
    """The Zero's USB port: commands to the simulated machine, its readings and the controller's log."""

    def __init__(self, port, log=None):
        import serial

        # Both lines released before the port opens, or opening it resets the chip.
        self.port = serial.Serial(timeout=0.2, write_timeout=2)
        self.port.port, self.port.baudrate, self.port.dtr, self.port.rts = port, 115200, False, False
        self.port.open()
        self.log = open(log, "a", encoding="utf-8") if log else None
        self.now, self.received, self.answers = {}, 0.0, []
        self.changed = threading.Condition()
        self.open = True
        threading.Thread(target=self._read, daemon=True).start()
        self.do("report 200")

    def _read(self):
        import serial

        buffer = b""
        while self.open:
            try:
                buffer += self.port.read(self.port.in_waiting or 1)
            except (serial.SerialException, OSError, TypeError):
                if self.open:
                    self._reopen()
                buffer = b""
                continue
            *lines, buffer = buffer.split(b"\n")
            for line in lines:
                self._take(line.decode("utf-8", "replace").rstrip())

    # The port goes away while the chip restarts.
    def _reopen(self):
        import serial

        self.port.close()
        while self.open:
            time.sleep(0.3)
            try:
                self.port.open()
                return
            except (serial.SerialException, OSError):
                pass

    def _take(self, line):
        if self.log:
            self.log.write(f"{time.time():.3f} {line}\n")
            self.log.flush()
        report, answer = REPORT.search(line), ANSWER.search(line)
        with self.changed:
            if report:
                try:
                    self.now = json.loads(report.group(1))
                    self.received = time.monotonic()
                except ValueError:
                    return
            elif answer:
                self.answers.append(answer.groups())
            self.changed.notify_all()

    def do(self, command, tries=3):
        for _ in range(tries):
            with self.changed:
                self.answers.clear()
                try:
                    self.port.write(f"\n!{command}\n".encode())
                except Exception:  # the port is away: the chip restarts
                    time.sleep(1)
                    continue
                if self.changed.wait_for(lambda: any(text.strip() == command for _, text in self.answers), 2):
                    if self.answers[-1][0] == "bad":
                        raise BenchError(f"the simulated machine does not know {command!r}")
                    return
        raise BenchError(f"no answer to {command!r} on {self.port.port}: does the board run a bench build?")

    def restart(self, pair=False):
        with self.changed:
            self.now = {}
            self.port.write(f"\n!restart {'pair' if pair else 'on'}\n".encode())
        time.sleep(3)
        self.do("report 200", tries=10)

    def read(self):
        with self.changed:
            if not self.changed.wait_for(lambda: self.now and time.monotonic() - self.received < 1, 5):
                raise BenchError("the simulated machine stopped reporting")
            return dict(self.now)

    def close(self):
        self.open = False
        self.port.close()


def find_display(host=None):
    """The display whose controller is the bench's. The owner's machine answers to the same kind of name."""
    seen = []
    for name in [host] if host else HOSTS:
        machine = gm.Machine(name)
        try:
            version = gm.ota_info(machine).get("controllerVersion") or ""
        except gm.GmError as error:
            seen.append(f"{name}: {error}")
            continue
        if version.startswith("bench-"):
            return machine
        machine.close()
        seen.append(f"{name}: its controller is {version or 'not connected'}, not the bench's")
    raise BenchError("no display with the bench's controller:\n  " + "\n  ".join(seen))


def cmd_prepare(args):
    display = find_display(args.host)
    status, _headers, body = display.http("POST", "/api/settings", form=SETTINGS)
    if status >= 400:
        raise BenchError(f"settings answered {status}: {body.decode(errors='replace').strip()}")
    after = display.http_json("GET", "/api/settings")
    print(json.dumps({key: after.get(key) for key in SETTINGS}, indent=2))
    print("Restart the display once, for its new name gaggimate-bench.local.")


# ---------------------------------------------------------------------------------------------------------------------
# Scenarios
# ---------------------------------------------------------------------------------------------------------------------

class Bench:
    def __init__(self, sim, display, display_port):
        self.sim, self.display, self.display_port = sim, display, display_port
        self.failures, self.peaks = [], {}

    def expect(self, what, good, seen=""):
        print(f"  {'ok  ' if good else 'FAIL'} {what}{f': {seen}' if seen != '' else ''}", flush=True)
        if not good:
            self.failures.append(what)

    def status(self):
        self.display.pump(0.05)
        return gm.decode_status(self.display.raw_status)

    def running(self):
        return bool((self.status().get("process") or {}).get("active"))

    def until(self, condition, seconds):
        """Follow both boards until condition(sim, status) holds; True if it did. Keeps the extremes in `peaks`."""
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            sim, status = self.sim.read(), self.status()
            for key in ("bar", "shown", "probe"):
                self.peaks[key] = max(self.peaks.get(key, -1e9), sim[key])
            if condition(sim, status):
                return True
        return False

    def wait(self, seconds):
        self.until(lambda sim, status: False, seconds)

    def start(self):
        """A machine at brew temperature, in Standby, with nothing wrong with it."""
        for command in ("knob 0", "basket none", "tank on", "stuck off", "mains on", "probe ok", "adc on", "range 16",
                        "grind 1", "brew off", "steam off"):
            self.sim.do(command)
        if not self.until(lambda sim, status: status.get("state") == "ready", 40):
            raise BenchError(f"the display is not ready: {self.status().get('state_message')}")
        if self.running():
            self.display.send({"tp": "req:process:deactivate"})
        self.mode("standby")
        self.sim.do("temp 93")
        self.peaks = {}

    def mode(self, name):
        gm.set_mode(self.display, name)

    def warm(self, seconds=90):
        """In Brew with the temperature settled."""
        self.mode("brew")
        self.wait(5)
        return self.until(lambda sim, status: abs(sim["shown"] - status["target_temp"]) < 2, seconds)

    def select(self, label):
        profiles = self.display.request("req:profiles:list").get("profiles") or []
        for profile in profiles:
            if label.lower() in profile.get("label", "").lower():
                self.display.request("req:profiles:select", {"id": profile["id"]})
                return
        raise BenchError(f"the display has no profile {label!r}")

    def activate(self):
        self.display.events.clear()
        self.display.send({"tp": "req:process:activate", "ignoreWarnings": True})
        return self.until(lambda sim, status: bool((status.get("process") or {}).get("active")), 5)

    def finish(self, seconds):
        return self.until(lambda sim, status: not (status.get("process") or {}).get("active"), seconds)

    def outputs_off(self, name="pump, valve off"):
        off = self.until(lambda sim, status: sim["pump"] == 0 and sim["valve"] == 0, 5)
        self.expect(name, off)


def link(b):
    """Both boards agree on what the sensors read"""
    b.start()
    b.sim.do("temp 60")
    b.wait(6)
    sim, status = b.sim.read(), b.status()
    offset = float(b.display.http_json("GET", "/api/settings")["temperatureOffset"])
    b.expect("temperature", abs(status["temp"] + offset - sim["probe"]) < 1, f"{status['temp']:.1f} + {offset:g} shown, "
                                                                        f"{sim['probe']:.1f} at the sensor")
    b.expect("pressure", abs(status["pressure"] - sim["bar"]) < 0.3, f"{status['pressure']:.2f}, {sim['bar']:.2f} bar")
    b.expect("heater off in Standby", sim["heater"] == 0)


def coffee(b):
    """A 9 bar espresso"""
    b.start()
    b.sim.do("basket coffee")
    b.select("9 Bar Espresso")
    b.expect("at temperature", b.warm())
    b.expect("starts", b.activate())
    b.expect("ends by itself", b.finish(60))
    b.outputs_off()
    b.expect("pressure", 8 < b.peaks["bar"] < 10.5, f"{b.peaks['bar']:.1f} bar at most")
    b.expect("coffee in the cup", 20 < b.sim.read()["cup"] < 70, f"{b.sim.read()['cup']:.0f} g")
    saved = b.until(lambda sim, status: any(e.get("tp") == "evt:history-shot-saved" for e in b.display.events), 20)
    b.expect("shot saved", saved)


def steam(b):
    """Heating up to steam, 40 s of steaming, back to Brew"""
    b.start()
    b.sim.do("temp 120")
    b.mode("steam")
    b.expect("at temperature", b.until(lambda sim, status: sim["shown"] > status["target_temp"] - 4, 120))
    before = b.sim.read()["wand"]
    b.sim.do("knob 1")
    b.wait(40)
    sim = b.sim.read()
    b.sim.do("knob 0")
    b.expect("steam", 8 < sim["wand"] - before < 40, f"{sim['wand'] - before:.0f} g at {sim['bar']:.1f} bar")
    b.expect("stays under the cut-off", b.peaks["probe"] < 170, f"{b.peaks['probe']:.0f} C at most")
    b.mode("brew")
    b.wait(3)
    b.expect("heater off above the target", b.sim.read()["heater"] == 0)
    b.outputs_off()


def water(b):
    """20 s of hot water through the wand"""
    b.start()
    b.mode("water")
    b.sim.do("knob 1")
    before = b.sim.read()["wand"]
    b.expect("starts", b.activate())
    b.wait(20)
    b.display.send({"tp": "req:process:deactivate"})
    b.outputs_off()
    poured = b.sim.read()["wand"] - before
    b.expect("water", 60 < poured < 140, f"{poured:.0f} ml")


def flush(b):
    """A flush of the group"""
    b.start()
    b.warm()
    b.display.request("req:flush:start")
    b.expect("valve opens", b.until(lambda sim, status: sim["valve"] == 1 and sim["pump"] > 50, 5))
    b.expect("ends by itself", b.finish(70))
    b.outputs_off()
    b.expect("water through the group", b.sim.read()["cup"] > 10, f"{b.sim.read()['cup']:.0f} g")


def backflush(b):
    """The backflush profile on a blind basket (100 s)"""
    b.start()
    b.sim.do("basket blind")
    b.select("Backflush")
    b.warm()
    b.expect("starts", b.activate())
    times = 0
    for _ in range(5):
        if b.until(lambda sim, status: sim["valve"] == 1 and sim["bar"] > 8, 25):
            times += 1
        b.until(lambda sim, status: sim["valve"] == 0, 15)
    b.expect("pressure five times", times == 5, times)
    b.expect("ends by itself", b.finish(20))
    b.outputs_off()


def descale(b):
    """The descaling profile with the wand open (up to 17 min)"""
    b.start()
    b.sim.do("knob 1")
    b.select("Descale")
    b.mode("brew")
    before = b.sim.read()["wand"]
    b.expect("starts", b.activate())
    b.expect("ends by itself", b.finish(1100))
    b.outputs_off()
    poured = b.sim.read()["wand"] - before
    b.expect("water", poured > 600, f"{poured:.0f} ml")


def probe_fault(b):
    """The thermocouple comes loose while the boiler heats"""
    b.start()
    b.sim.do("temp 50")
    b.mode("brew")
    b.expect("heats", b.until(lambda sim, status: sim["heater"] > 50, 10))
    at = b.sim.read()["t"]
    b.sim.do("probe open")
    b.wait(8)
    sim = b.sim.read()
    b.expect("heater off within 4 s", sim["heater"] == 0 and sim["t"] - sim["heaterIdle"] - at < 4,
             f"{sim['t'] - sim['heaterIdle'] - at:.1f} s")
    b.expect("the display shows the fault", bool(b.status().get("error")), b.status().get("state_message"))
    b.sim.do("probe ok")
    b.wait(5)
    b.expect("stays off", b.sim.read()["heater"] == 0)
    restart(b)


def overheat(b):
    """The heater's relay welds shut: the controller has to stop at 170 C"""
    b.start()
    b.sim.do("temp 140")
    b.mode("steam")
    b.sim.do("stuck on")
    b.expect("reaches the cut-off", b.until(lambda sim, status: sim["probe"] > 172, 90))
    b.expect("the display shows the fault", b.until(lambda sim, status: bool(status.get("error")), 5),
             b.status().get("state_message"))
    b.expect("heater output off", b.sim.read()["heater"] == 0)
    b.outputs_off()
    b.sim.do("stuck off")
    b.sim.do("temp 93")
    restart(b)


def restart(b):
    """The controller restarts and the display finds it again"""
    started = time.monotonic()
    b.sim.restart()
    b.display.raw_status.clear()
    back = b.until(lambda sim, status: status.get("state") == "ready" and not status.get("error"), 60)
    b.expect("link back after a controller restart", back, f"{time.monotonic() - started:.0f} s")


def lost_link(b):
    """The display goes silent while the boiler heats: the outputs stop 20 to 23 s later"""
    import serial

    if not b.display_port:
        raise BenchError("lost_link holds the display in reset: give its port with --display")
    b.start()
    b.sim.do("temp 25")
    b.mode("brew")
    b.expect("heats", b.until(lambda sim, status: sim["heater"] > 50, 10))
    held = serial.Serial()
    held.port, held.baudrate, held.dtr, held.rts = b.display_port, 115200, False, True  # RTS pulls EN low
    at = b.sim.read()["t"]
    held.open()
    try:
        sim = b.sim.read()
        while sim["t"] < at + 27:
            sim = b.sim.read()
            if sim["shown"] > 85:
                b.sim.do("temp 25")  # still cold, so that the heater would stay on
            time.sleep(0.2)
    finally:
        held.rts = False
        held.close()
    stopped = sim["t"] - sim["heaterIdle"] - at
    b.expect("heater off after 18 to 23 s", sim["heater"] == 0 and 18 <= stopped <= 23, f"{stopped:.1f} s")
    b.display.reset()
    for _ in range(20):
        time.sleep(3)
        try:
            b.display.status()
            break
        except gm.GmError:
            b.display.reset()
    b.expect("link back", b.until(lambda sim, status: status.get("state") == "ready", 60))


SCENARIOS = {f.__name__.replace("_", "-"): f for f in
             (link, coffee, steam, water, flush, backflush, probe_fault, overheat, restart, lost_link, descale)}
ONLY_WHEN_NAMED = {"descale"}


def cmd_run(args):
    names = args.scenarios or [n for n in SCENARIOS
                               if n not in ONLY_WHEN_NAMED and (n != "lost-link" or args.display)]
    unknown = [n for n in names if n not in SCENARIOS]
    if unknown:
        raise BenchError(f"no scenario {', '.join(unknown)}; there are {', '.join(SCENARIOS)}")
    sim = Simulated(args.controller, args.log)
    results = {}
    try:
        display = find_display(args.host)
        info = gm.versions(gm.ota_info(display))
        print(f"display {info['module'] or 'unnamed build'}, controller {info['controller']}")
        for name in names:
            print(f"{name}: {SCENARIOS[name].__doc__.strip()}", flush=True)
            bench = Bench(sim, display, args.display)
            try:
                SCENARIOS[name](bench)
            except (BenchError, gm.GmError) as error:
                bench.expect("runs to its end", False, error)
            results[name] = bench.failures
    finally:
        sim.close()
    failed = {name: what for name, what in results.items() if what}
    print(f"{len(results) - len(failed)} of {len(results)} scenarios passed"
          + "".join(f"\n  {name}: {', '.join(what)}" for name, what in failed.items()))
    return 1 if failed else 0


def cmd_do(args):
    sim = Simulated(args.controller)
    try:
        for command in args.commands:
            if command in ("restart on", "restart pair"):
                sim.restart(command.endswith("pair"))
            else:
                sim.do(command)
        print(json.dumps(sim.read()))
    finally:
        sim.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--checkout", help="upstream's checkout (default: gm-testbench next to this repository)")
    commands = parser.add_subparsers(dest="command", required=True)

    p = commands.add_parser("build", help="check out and build upstream with the bench's layer")
    which = p.add_mutually_exclusive_group()
    which.add_argument("--ref", default="master", help="upstream's branch, tag or full commit (default: master)")
    which.add_argument("--pr", type=int, help="an upstream pull request, merged into its base")
    p.add_argument("--only", choices=["controller", "display"])
    p.set_defaults(run=cmd_build)

    p = commands.add_parser("flash", help="load what was built, over USB")
    p.add_argument("--controller", metavar="PORT")
    p.add_argument("--display", metavar="PORT")
    p.set_defaults(run=cmd_flash)

    commands.add_parser("ports", help="list the serial ports").set_defaults(run=cmd_ports)

    p = commands.add_parser("prepare", help="give the bench's display its name and settings (once)")
    p.add_argument("--host")
    p.set_defaults(run=cmd_prepare)

    p = commands.add_parser("run", help=f"run scenarios: {', '.join(SCENARIOS)} (default: all but descale)")
    p.add_argument("scenarios", nargs="*")
    p.add_argument("--controller", metavar="PORT", required=True)
    p.add_argument("--display", metavar="PORT", help="needed for lost-link")
    p.add_argument("--host")
    p.add_argument("--log", help="file for the controller's log")
    p.set_defaults(run=cmd_run)

    p = commands.add_parser("do", help='command the simulated machine, e.g. do --controller COM5 "knob 1" "temp 93"')
    p.add_argument("commands", nargs="*")
    p.add_argument("--controller", metavar="PORT", required=True)
    p.set_defaults(run=cmd_do)

    args = parser.parse_args()
    try:
        return args.run(args) or 0
    except (BenchError, gm.GmError) as error:
        print(f"bench.py: {error}", file=sys.stderr)
        return 1
    except subprocess.CalledProcessError as error:
        return error.returncode


if __name__ == "__main__":
    sys.exit(main())
