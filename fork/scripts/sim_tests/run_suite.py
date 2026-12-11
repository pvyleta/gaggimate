"""Start the display simulator on an empty state, run the tests in this folder against it, then stop it (T-85).

    python3 fork/scripts/sim_tests/run_suite.py [--target upstream] [-k PATTERN] [-v] [-f]

The simulator is the one PlatformIO built for display-sim: <workspace>/build/display-sim/program, where the workspace
is $PLATFORMIO_WORKSPACE_DIR or else this checkout's .pio, as for `pio run -e display-sim`. fork/scripts/sim.sh test sets it
in WSL, after the build and once it holds the simulator's port; CI runs this straight after its own build.

The simulator runs in a new temporary folder (under $TMPDIR), so it starts on an empty sim_data/: the Default profile
and no shots. That folder holds the simulator's output in sim.log. It is deleted when every test passes, and kept, with
the last lines of the log printed, when one fails.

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


def simulator_program():
    workspace = os.environ.get("PLATFORMIO_WORKSPACE_DIR") or os.path.join(ROOT, ".pio")
    return os.path.join(os.path.abspath(workspace), "build", "display-sim", "program")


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


def start_simulator(program, folder, log_path, start_timeout, settings=None):
    if settings:  # stored settings the firmware finds at its start (sim/platform/Preferences.h)
        os.makedirs(os.path.join(folder, "sim_data", "nvs"), exist_ok=True)
        with open(os.path.join(folder, "sim_data", "nvs", "controller.json"), "w", encoding="utf-8") as f:
            json.dump(settings, f)
    # GAGGIMATE_SIM_OTA_OFFER: the update check finds an update, so that a test can press Update (sim/web/GitHubOTA.h).
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", GAGGIMATE_SIM_OTA_OFFER="1")
    with open(log_path, "wb") as log:
        process = subprocess.Popen([program], cwd=folder, env=env, stdin=subprocess.DEVNULL, stdout=log,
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
    args = parser.parse_args()

    program = simulator_program()
    if not (os.path.isfile(program) and os.access(program, os.X_OK)):
        sys.exit(f"run_suite.py: no simulator at {program}; build it first (pio run -e display-sim)")
    if port_answers():
        sys.exit(f"run_suite.py: something already answers on port {PORT}; stop that simulator first")

    folder = tempfile.mkdtemp(prefix="gm-sim-test-")
    log_path = os.path.join(folder, "sim.log")
    print(f"run_suite.py: starting {program} in {folder}", flush=True)
    try:
        process = start_simulator(program, folder, log_path, args.start_timeout)
    except RuntimeError as e:
        sys.exit(f"run_suite.py: {e}; its output: {log_path}")

    passed = False
    try:
        passed = run_tests(args.target, args.patterns, args.verbose, args.failfast)
        if process.poll() is not None:
            print(f"run_suite.py: the simulator ended during the tests (exit status {process.returncode})",
                  file=sys.stderr)
            passed = False
    finally:
        stop(process)
    # The fork's: what only a start of the simulator shows, with its settings stored beforehand.
    if passed and args.target == "fork":
        boot_folder = tempfile.mkdtemp(prefix="gm-sim-boot-")
        boot_log = os.path.join(boot_folder, "sim.log")
        try:
            process = start_simulator(program, boot_folder, boot_log, args.start_timeout, {"sm": "1"})  # startup mode Brew
        except RuntimeError as e:
            sys.exit(f"run_suite.py: {e}; its output: {boot_log}")
        try:
            passed = run_tests(args.target, args.patterns, args.verbose, args.failfast, "boot_*.py")
        finally:
            stop(process)
        if passed:
            shutil.rmtree(boot_folder, ignore_errors=True)
        else:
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
