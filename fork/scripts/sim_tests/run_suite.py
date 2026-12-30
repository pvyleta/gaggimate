"""Start the display simulator on an empty state, run the tests in this folder against it, then stop it (T-85).

    python3 fork/scripts/sim_tests/run_suite.py [--target upstream] [-k PATTERN] [-v] [-f]

The simulator is the one PlatformIO built for display-sim, or for the env in $GM_SIM_ENV (display-sim-wide: the wide
display): <workspace>/build/<env>/program, where the workspace is $PLATFORMIO_WORKSPACE_DIR or else this checkout's
.pio, as for `pio run -e display-sim`. fork/scripts/sim.sh test sets it in WSL, after the build and once it holds the simulator's port; CI runs this straight after its own build.

The simulator runs in a new temporary folder (under $TMPDIR), so it starts on an empty sim_data/: the Default profile
and no shots. That folder holds the simulator's output in sim.log. It is deleted when every test passes, and kept, with
the last lines of the log printed, when one fails. For the fork, the tests begin once the controller update at start has
confirmed (wait_for_update_at_start).

No argument names a file or a command: the program and the folders come from the build and from tempfile.
"""

import argparse
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))  # fork/scripts/sim_tests
PORT = 8080  # fixed in the simulator (sim/web/ESPAsyncWebServer.cpp maps port 80 to 8080)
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
    ("boot_save_and_restart.py", None, None),  # ends the simulator
)
if os.environ.get("GM_SIM_ENV", "").startswith("display-sim-wide"):  # the drinks UI's start screen
    BOOTS += (
        ("boot_welcome.py", None, None),
        ("boot_welcome_seen.py", {"welcome_ok": "1"}, None),
        ("boot_no_clock.py", {"welcome_ok": "1"}, {"GAGGIMATE_SIM_CLOCK_MS": "-1"}),
    )


def simulator_program():
    workspace = os.environ.get("PLATFORMIO_WORKSPACE_DIR") or os.path.join(ROOT, ".pio")
    # GM_SIM_ENV picks another simulator env, such as display-sim-wide (the wide display, ADR 47).
    env = os.environ.get("GM_SIM_ENV") or "display-sim"
    return os.path.join(os.path.abspath(workspace), "build", env, "program")


def port_answers(timeout=1.0):
    try:
        with urllib.request.urlopen(f"http://127.0.0.1:{PORT}/api/status", timeout=timeout) as response:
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


def start_simulator(program, folder, log_path, start_timeout, settings=None, environment=None, arguments=()):
    if settings:  # stored settings the firmware finds at its start (sim/platform/Preferences.h)
        os.makedirs(os.path.join(folder, "sim_data", "nvs"), exist_ok=True)
        with open(os.path.join(folder, "sim_data", "nvs", "controller.json"), "w", encoding="utf-8") as f:
            json.dump(settings, f)
    # GAGGIMATE_SIM_OTA_OFFER: the update check finds an update, so that a test can press Update (sim/web/GitHubOTA.h).
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", GAGGIMATE_SIM_OTA_OFFER="1", **(environment or {}))
    with open(log_path, "wb") as log:
        process = subprocess.Popen([program, *arguments], cwd=folder, env=env, stdin=subprocess.DEVNULL, stdout=log,
                                   stderr=subprocess.STDOUT)
    deadline = time.monotonic() + start_timeout
    while not port_answers():
        if process.poll() is not None:
            print(tail(log_path), file=sys.stderr)
            raise RuntimeError(f"the simulator ended with exit status {process.returncode} before it answered")
        if time.monotonic() > deadline:
            stop(process)
            raise RuntimeError(f"the simulator did not answer on port {PORT} within {start_timeout} s")
        time.sleep(0.5)
    return process


def wait_for_update_at_start(process, timeout):
    """The fork's simulator updates its stand-in controller at start (fork/display/ControllerSlots.cpp). Until that update
    sends, the status reads "ready"; a test that leaves Standby meanwhile makes the update wait for the next Standby, which a
    later test's tearDown selects, and the update then runs during the test after it: it refuses profile requests and
    restarts the controller (#295). So the tests begin once the controller log shows the update confirmed."""
    deadline = time.monotonic() + timeout
    text = ""
    while True:
        try:
            url = f"http://127.0.0.1:{PORT}/api/controller/log?since=0"
            with urllib.request.urlopen(url, timeout=2) as response:
                text = response.read().decode("utf-8", errors="replace")
        except (urllib.error.URLError, OSError):
            pass
        if UPDATE_AT_START_DONE in text:
            return
        if process.poll() is not None:
            raise RuntimeError(f"the simulator ended with exit status {process.returncode} during the update at start")
        if time.monotonic() > deadline:
            raise RuntimeError(f"no {UPDATE_AT_START_DONE!r} in the controller log within {timeout:.0f} s:\n{text}")
        time.sleep(0.5)


def run_tests(target, patterns, verbose, failfast, files="test_*.py"):
    # The test module reads these when it is imported, which discover() does.
    os.environ["GM_SIM_HOST"] = f"127.0.0.1:{PORT}"
    os.environ["GM_SIM_TARGET"] = target
    loader = unittest.TestLoader()
    if patterns:
        # As unittest's own -k: a pattern without a wildcard matches any part of a test's name.
        loader.testNamePatterns = [p if "*" in p else f"*{p}*" for p in patterns]
    suite = loader.discover(HERE, pattern=files, top_level_dir=HERE)
    result = unittest.TextTestRunner(verbosity=1 + verbose, failfast=failfast).run(suite)
    return result.wasSuccessful()


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--target", choices=("fork", "upstream"), default="fork",
                        help="upstream skips the tests of fork features (GM_SIM_TARGET)")
    parser.add_argument("-k", dest="patterns", action="append", default=[],
                        help="only the tests whose name contains this (or matches it, with *), as unittest's -k")
    parser.add_argument("-v", dest="verbose", action="count", default=0, help="name each test as it runs")
    parser.add_argument("-f", dest="failfast", action="store_true", help="stop at the first failure")
    parser.add_argument("--start-timeout", type=float, default=60, help="seconds for the simulator to answer")
    parser.add_argument("--update-timeout", type=float, default=120,
                        help="seconds for the fork's controller update at start to confirm, before the first test")
    args = parser.parse_args()

    program = simulator_program()
    if not (os.path.isfile(program) and os.access(program, os.X_OK)):
        sys.exit(f"run_suite.py: no simulator at {program}; build it first (pio run -e {os.environ.get('GM_SIM_ENV') or 'display-sim'})")
    if port_answers():
        sys.exit(f"run_suite.py: something already answers on port {PORT}; stop that simulator first")

    folder = tempfile.mkdtemp(prefix="gm-sim-test-")
    log_path = os.path.join(folder, "sim.log")
    print(f"run_suite.py: starting {program} in {folder}", flush=True)
    try:
        process = start_simulator(program, folder, log_path, args.start_timeout)
    except RuntimeError as e:
        sys.exit(f"run_suite.py: {e}; its output: {log_path}")
    if args.target == "fork":
        try:
            wait_for_update_at_start(process, args.update_timeout)
        except RuntimeError as e:
            stop(process)
            sys.exit(f"run_suite.py: {e}\nthe simulator's output: {log_path}")

    passed = False
    try:
        passed = run_tests(args.target, args.patterns, args.verbose, args.failfast)
        if process.poll() is not None:
            print(f"run_suite.py: the simulator ended during the tests (exit status {process.returncode})",
                  file=sys.stderr)
            passed = False
    finally:
        stop(process)
    # The fork's: what only a start of the simulator shows, each with its own settings and environment.
    for files, settings, environment in BOOTS if args.target == "fork" else ():
        if not passed:
            break
        boot_folder = tempfile.mkdtemp(prefix="gm-sim-boot-")
        boot_log = os.path.join(boot_folder, "sim.log")
        os.makedirs(os.path.join(boot_folder, "sim_data", "littlefs"))
        with open(os.path.join(boot_folder, "sim_data", "littlefs", "log.txt"), "w", encoding="utf-8") as f:
            f.write("logged before the power-off\n")  # the display's log of the run before (boot_wifi_never.py)
        try:
            process = start_simulator(program, boot_folder, boot_log, args.start_timeout, settings, environment)
        except RuntimeError as e:
            sys.exit(f"run_suite.py: {e}; its output: {boot_log}")
        os.environ["GM_SIM_LOG"] = boot_log
        try:
            passed = run_tests(args.target, args.patterns, args.verbose, args.failfast, files)
        finally:
            stop(process)
        if passed:
            shutil.rmtree(boot_folder, ignore_errors=True)
        else:
            shutil.rmtree(folder, ignore_errors=True)
            folder, log_path = boot_folder, boot_log
    if passed:
        shutil.rmtree(folder, ignore_errors=True)
        print(f"run_suite.py: passed ({args.target})")
        return 0
    print(f"--- last lines of {log_path} ---", file=sys.stderr)
    print(tail(log_path), file=sys.stderr)
    print(f"run_suite.py: FAILED ({args.target}); the simulator's folder and log are kept: {folder}")
    return 1


if __name__ == "__main__":
    sys.exit(main())
