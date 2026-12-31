"""Run the tests in this folder against the display simulator, several simulators side by side (T-85).

    python3 fork/scripts/sim_tests/run_suite.py [--target upstream] [-k PATTERN] [-v] [-f] [--list]
                                                [--jobs N] [--real-clock]

The simulator is the one PlatformIO built for display-sim, or for the env in $GM_SIM_ENV (display-sim-wide: the wide
display): <workspace>/build/<env>/program, where the workspace is $PLATFORMIO_WORKSPACE_DIR or else this checkout's
.pio, as for `pio run -e display-sim`. fork/scripts/sim.sh test sets it in WSL, after the build and once it holds the simulator's port; CI runs this straight after its own build.

Each test class and each boot_*.py file is a part: it gets a simulator of its own, so no part sees what another one left.
--jobs of them run at a time, each on its own port. Their clocks move only while a test waits (simtime.py), so a test
takes the time the PC needs to compute it. Upstream's simulator can do neither.

A simulator runs in a new temporary folder (under $TMPDIR), so it starts on an empty sim_data/: the Default profile
and no shots. That folder holds the simulator's output in sim.log. It is deleted when the part's tests pass, and kept,
with the last lines of the log printed, when one fails. For the fork, the tests of a class begin once the controller
update at start has confirmed (wait_for_update_at_start).

No argument names a file or a command: the program and the folders come from the build and from tempfile.
"""

import argparse
import collections
import concurrent.futures
import json
import os
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))  # fork/scripts/sim_tests
PORT = 8080  # the simulator's own (sim/web/ESPAsyncWebServer.cpp)
DEFAULT_JOBS = os.cpu_count() or 4
STOPPED = 3  # a part's exit status when its simulator was stopped from outside (sim.sh stop)
# The last line of the fork's controller update at start in the simulator: its stand-in controller runs sim-old in slot A,
# and the module carries sim-new (sim/comms/SimJ1.cpp). test_display_sim.ControllerLogTests checks the steps before it.
UPDATE_AT_START_DONE = "controller update: slot B runs sim-new, confirmed"

# The starts of the simulator that have tests of their own: the test file, the stored settings and the environment.
BOOTS = (
    ("boot_startup_mode.py", {"sm": "1"}, None),  # startup mode Brew
    ("boot_wifi_late.py", None, {"GAGGIMATE_SIM_WIFI_JOIN_MS": "8000"}),
    ("boot_wifi_never.py", None, {"GAGGIMATE_SIM_WIFI_JOIN_MS": "-1"}),
    ("boot_wifi_back.py", {"sm": "1", "welcome_ok": "1"}, {"GAGGIMATE_SIM_WIFI_ON_MS": "20000"}),
    ("boot_wifi_lost.py", {"sm": "1", "welcome_ok": "1"}, {"GAGGIMATE_SIM_WIFI_OFF_MS": "15000"}),
    ("boot_wifi_deaf.py", {"sm": "1", "welcome_ok": "1"}, {"GAGGIMATE_SIM_WIFI_DEAF_MS": "1"}),
    ("boot_wifi_refused.py", None, {"GAGGIMATE_SIM_WIFI_ON_MS": "20000", "GAGGIMATE_SIM_WIFI_DEAF_MS": "1"}),
    ("boot_save_and_restart.py", None, None),  # ends the simulator
)
if os.environ.get("GM_SIM_ENV", "").startswith("display-sim-wide"):  # the drinks UI's start screen
    BOOTS += (
        ("boot_welcome.py", None, None),
        ("boot_welcome_seen.py", {"welcome_ok": "1"}, None),
        ("boot_no_clock.py", {"welcome_ok": "1"}, {"GAGGIMATE_SIM_CLOCK_MS": "-1"}),
    )


# The test classes start past the wide display's Welcome, which would hide what they look at (boot_welcome.py tests it).
CLASS_SETTINGS = {"welcome_ok": "1"}


def simulator_program():
    workspace = os.environ.get("PLATFORMIO_WORKSPACE_DIR") or os.path.join(ROOT, ".pio")
    # GM_SIM_ENV picks another simulator env, such as display-sim-wide (the wide display, ADR 47).
    env = os.environ.get("GM_SIM_ENV") or "display-sim"
    return os.path.join(os.path.abspath(workspace), "build", env, "program")


class SimulatorStopped(RuntimeError):
    """Somebody stopped the simulator (sim.sh stop): it ended without a crash, and not by our own stop()."""


def ended(process, when):
    kind = SimulatorStopped if process.returncode in (0, -signal.SIGTERM) else RuntimeError
    return kind(f"the simulator ended with exit status {process.returncode} {when}")


def reserve_port():
    """A socket on a free port, for as long as it is open: only a socket that allows it, as the simulator's does, can
    listen there meanwhile."""
    reserved = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    reserved.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    reserved.bind(("127.0.0.1", 0))
    return reserved


def port_answers(timeout=1.0, port=PORT):
    try:
        with urllib.request.urlopen(f"http://127.0.0.1:{port}/api/status", timeout=timeout) as response:
            return response.status == 200
    except (urllib.error.URLError, OSError):
        return False


def stop(process):
    if process.poll() is not None:
        return
    process.send_signal(signal.SIGTERM)
    try:
        process.wait(5)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()


def tail(path, lines=60):
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        return "".join(f.readlines()[-lines:])


def start_simulator(program, folder, log_path, start_timeout, settings=None, environment=None, arguments=(), port=PORT,
                    clock=time):
    """clock: simtime, for a simulator with a mocked clock."""
    if settings:  # stored settings the firmware finds at its start (sim/platform/Preferences.h)
        os.makedirs(os.path.join(folder, "sim_data", "nvs"), exist_ok=True)
        with open(os.path.join(folder, "sim_data", "nvs", "controller.json"), "w", encoding="utf-8") as f:
            json.dump(settings, f)
    # GAGGIMATE_SIM_OTA_OFFER: the update check finds an update, so that a test can press Update (sim/web/GitHubOTA.h).
    # SDL draws by itself and without waiting for a screen's refresh: with several simulators at a time, OpenGL in
    # software takes most of the PC, and the wait is real time.
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_RENDER_DRIVER="software", SDL_RENDER_VSYNC="0",
               GAGGIMATE_SIM_OTA_OFFER="1", GAGGIMATE_SIM_PORT=str(port), **(environment or {}))
    fds = ()
    if clock is not time:
        fds = (clock.start().fileno(),)
        env["GAGGIMATE_SIM_CLOCK_FD"] = str(fds[0])
    with open(log_path, "wb") as log:
        process = subprocess.Popen([program, *arguments], cwd=folder, env=env, stdin=subprocess.DEVNULL, stdout=log,
                                   stderr=subprocess.STDOUT, pass_fds=fds)
    if fds:
        clock.started()
    deadline = clock.monotonic() + start_timeout
    try:
        while not port_answers(port=port):
            if process.poll() is not None:
                print(tail(log_path), file=sys.stderr)
                raise ended(process, "before it answered")
            if clock.monotonic() > deadline:
                raise RuntimeError(f"the simulator did not answer on port {port} within {start_timeout} s")
            clock.sleep(0.05)
    except BaseException:
        stop(process)
        raise
    return process


def wait_for_update_at_start(process, timeout, port=PORT, clock=time):
    """The fork's simulator updates its stand-in controller at start (fork/display/ControllerSlots.cpp). Until that update
    sends, the status reads "ready"; a test that leaves Standby meanwhile makes the update wait for the next Standby, which a
    later test's tearDown selects, and the update then runs during the test after it: it refuses profile requests and
    restarts the controller (#295). So the tests begin once the controller log shows the update confirmed."""
    deadline = clock.monotonic() + timeout
    text = ""
    while True:
        try:
            url = f"http://127.0.0.1:{port}/api/controller/log?since=0"
            with urllib.request.urlopen(url, timeout=2) as response:
                text = response.read().decode("utf-8", errors="replace")
        except (urllib.error.URLError, OSError):
            pass
        if UPDATE_AT_START_DONE in text:
            return
        if process.poll() is not None:
            raise ended(process, "during the update at start")
        if clock.monotonic() > deadline:
            raise RuntimeError(f"no {UPDATE_AT_START_DONE!r} in the controller log within {timeout:.0f} s:\n{text}")
        clock.sleep(0.05)


def load_tests(target, patterns=(), port=PORT):
    """{part: its tests}: a part is a test class of test_display_sim.py, or a boot file by its name without .py."""
    # The test files read these when they are imported, which discover() does.
    os.environ["GM_SIM_HOST"] = f"127.0.0.1:{port}"
    os.environ["GM_SIM_TARGET"] = target
    loader = unittest.TestLoader()
    if patterns:
        # As unittest's own -k: a pattern without a wildcard matches any part of a test's name.
        loader.testNamePatterns = [p if "*" in p else f"*{p}*" for p in patterns]
    parts = collections.defaultdict(list)
    for test in each_test(loader.discover(HERE, pattern="test_*.py", top_level_dir=HERE)):
        parts[type(test).__name__].append(test)
    for files, _settings, _environment in BOOTS if target == "fork" else ():
        for test in each_test(loader.discover(HERE, pattern=files, top_level_dir=HERE)):
            parts[files.removesuffix(".py")].append(test)
    return parts


def each_test(suite):
    for test in suite:
        if isinstance(test, unittest.TestSuite):
            yield from each_test(test)
        else:
            yield test


def skipped_whole(tests):
    """A class that this simulator or target skips whole needs no simulator."""
    return all(getattr(test, "__unittest_skip__", False) for test in tests)


def run_tests(tests, args):
    runner = unittest.TextTestRunner(verbosity=1 + args.verbose, failfast=args.failfast)
    return runner.run(unittest.TestSuite(tests)).wasSuccessful()


def run_part(args):
    """In a process of its own: one part, on a new simulator."""
    port = PORT  # upstream's simulator has only this one
    if args.target == "fork":
        reserved = reserve_port()  # until this process ends
        port = reserved.getsockname()[1]
    # Before the simulator starts: its clock runs on while Python imports the tests.
    tests = load_tests(args.target, args.patterns, port)[args.part]
    if skipped_whole(tests):
        return 0 if run_tests(tests, args) else 1
    if port_answers(port=port):
        sys.exit(f"run_suite.py: something already answers on port {port}; stop that simulator first")
    sys.path.insert(0, os.path.join(HERE, "..", "bench"))
    import gm
    import simtime

    clock = time
    if not args.real_clock:
        clock = simtime
        simtime.use_in(gm)
    boot = {files.removesuffix(".py"): (settings, environment) for files, settings, environment in BOOTS}
    settings, environment = boot.get(args.part, (CLASS_SETTINGS if args.target == "fork" else None, None))

    folder = tempfile.mkdtemp(prefix="gm-sim-test-")
    log_path = os.environ["GM_SIM_LOG"] = os.path.join(folder, "sim.log")
    if args.part in boot:
        os.makedirs(os.path.join(folder, "sim_data", "littlefs"))
        with open(os.path.join(folder, "sim_data", "littlefs", "log.txt"), "w", encoding="utf-8") as f:
            f.write("logged before the power-off\n")  # the display's log of the run before (boot_wifi_never.py)
    try:
        process = start_simulator(simulator_program(), folder, log_path, args.start_timeout, settings, environment,
                                  port=port, clock=clock)
    except RuntimeError as e:
        print(f"run_suite.py: {e}; its output: {log_path}", file=sys.stderr)
        return STOPPED if isinstance(e, SimulatorStopped) else 1
    passed = stopped = False
    try:
        if args.target == "fork" and args.part not in boot:
            wait_for_update_at_start(process, args.update_timeout, port, clock)
        passed = run_tests(tests, args)
        if process.poll() is not None and args.part != "boot_save_and_restart":
            print(f"run_suite.py: the simulator ended during the tests (exit status {process.returncode})",
                  file=sys.stderr)
            passed = False
            stopped = process.returncode in (0, -signal.SIGTERM)  # not a crash
    except RuntimeError as e:
        print(f"run_suite.py: {e}", file=sys.stderr)
        stopped = isinstance(e, SimulatorStopped)
    finally:
        stop(process)
    if passed:
        shutil.rmtree(folder, ignore_errors=True)
        return 0
    print(f"--- last lines of {log_path} ---\n{tail(log_path)}", file=sys.stderr)
    print(f"the simulator's folder and log are kept: {folder}", file=sys.stderr)
    return STOPPED if stopped else 1


def run_parts(args, parts):
    """Every part in a process of its own, args.jobs at a time. Returns the names of those that failed."""
    command = [sys.executable, os.path.abspath(__file__), "--target", args.target]
    command += [f"-k={pattern}" for pattern in args.patterns] + ["-v"] * args.verbose + ["-f"] * args.failfast
    command += ["--real-clock"] * args.real_clock
    command += [f"--start-timeout={args.start_timeout}", f"--update-timeout={args.update_timeout}"]
    environment = dict(os.environ, PYTHONUNBUFFERED="1")

    stop_all = threading.Event()  # after -f's first failure or a stopped simulator: start no other part

    def run(part):
        if stop_all.is_set():
            return None, 0
        started = time.monotonic()
        result = subprocess.run([*command, "--part", part], env=environment, text=True, encoding="utf-8",
                                errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if result.returncode == STOPPED or (result.returncode and args.failfast):
            stop_all.set()
        return result, time.monotonic() - started

    failed = []
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        # The parts with the most tests first, so that no long one is left for the end.
        running = {pool.submit(run, part): part for part in sorted(parts, key=lambda part: -len(parts[part]))}
        for done in concurrent.futures.as_completed(running):
            result, seconds = done.result()
            if result is None:
                continue
            print(f"=== {running[done]}: {'FAILED' if result.returncode else 'passed'} in {seconds:.0f} s", flush=True)
            if result.returncode or args.verbose:
                print(result.stdout, flush=True)
            if result.returncode:
                failed.append(running[done])
    return failed


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--target", choices=("fork", "upstream"), default="fork",
                        help="upstream skips the tests of fork features (GM_SIM_TARGET)")
    parser.add_argument("-k", dest="patterns", action="append", default=[],
                        help="only the tests whose name contains this (or matches it, with *), as unittest's -k")
    parser.add_argument("--list", action="store_true", help="print the names of the tests and run nothing")
    parser.add_argument("-v", dest="verbose", action="count", default=0, help="name each test")
    parser.add_argument("-f", dest="failfast", action="store_true", help="stop at the first failure")
    parser.add_argument("--jobs", type=int, default=DEFAULT_JOBS, help="simulators at a time (default: one per CPU, %(default)s)")
    parser.add_argument("--real-clock", action="store_true", help="the simulators' clocks run as the PC's does")
    parser.add_argument("--start-timeout", type=float, default=60, help="seconds for the simulator to answer")
    parser.add_argument("--update-timeout", type=float, default=120,
                        help="seconds for the fork's controller update at start to confirm, before the first test")
    parser.add_argument("--part", help=argparse.SUPPRESS)  # how run_parts() starts this script again
    args = parser.parse_args()
    if args.part:
        return run_part(args)
    if args.jobs < 1:
        parser.error("--jobs starts at 1")
    if args.target == "upstream":
        args.jobs, args.real_clock = 1, True

    parts = load_tests(args.target, args.patterns)
    if args.list:
        for tests in parts.values():
            for test in tests:
                print(test.id())
        return 0
    if not parts:
        sys.exit("run_suite.py: no test has such a name")
    program = simulator_program()
    if not (os.path.isfile(program) and os.access(program, os.X_OK)):
        sys.exit(f"run_suite.py: no simulator at {program}; build it first (pio run -e {os.environ.get('GM_SIM_ENV') or 'display-sim'})")

    started = time.monotonic()
    print(f"run_suite.py: {sum(map(len, parts.values()))} tests in {len(parts)} parts on {program}, {args.jobs} at a time, "
          f"on {'the real' if args.real_clock else 'a mocked'} clock", flush=True)
    failed = run_parts(args, parts)
    took = f"in {time.monotonic() - started:.0f} s"
    if failed:
        print(f"run_suite.py: FAILED ({args.target}) {took}: {', '.join(failed)}")
        return 1
    print(f"run_suite.py: passed ({args.target}) {took}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
