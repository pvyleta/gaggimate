"""Start the display simulator on an empty state, run the tests in this folder against it, then stop it (T-85).

    python3 scripts/sim_tests/run_suite.py --program .pio/build/display-sim/program [--target upstream] [-- -k brew -v]

scripts/sim.sh test does this in WSL, after the build and once it holds the simulator's port; CI runs it directly on
Linux. Arguments after `--` go to `python -m unittest discover` (-k PATTERN, -v, -f). The simulator's output is
written to sim.log in the data folder, and its last lines are printed when a test fails.

The simulator keeps its state in sim_data/ under the folder it runs in. --data names that folder; without it a new
temporary one is used. A named folder must be empty or one this script made before (it holds .gm-sim-test), because
it is emptied first: the tests expect a first start, with the Default profile and no shots.
"""

import argparse
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = 8080  # fixed in the simulator (sim/web/ESPAsyncWebServer.cpp maps port 80 to 8080)
MARKER = ".gm-sim-test"


def port_answers(timeout=1.0):
    try:
        with urllib.request.urlopen(f"http://127.0.0.1:{PORT}/api/status", timeout=timeout) as response:
            return response.status == 200
    except (urllib.error.URLError, OSError):
        return False


def prepare_data(path):
    if path is None:
        path = tempfile.mkdtemp(prefix="gm-sim-test-")
    else:
        path = os.path.abspath(path)
        os.makedirs(path, exist_ok=True)
        entries = os.listdir(path)
        if entries and MARKER not in entries:
            sys.exit(f"run_suite.py: {path} is not empty and not a folder this script made; not emptying it")
        for entry in entries:
            full = os.path.join(path, entry)
            if os.path.isdir(full) and not os.path.islink(full):
                shutil.rmtree(full)
            else:
                os.remove(full)
    open(os.path.join(path, MARKER), "w").close()
    return path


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


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--program", required=True, help="the simulator, .pio/build/display-sim/program")
    parser.add_argument("--data", help="folder the simulator runs in (emptied first); default: a new temporary one")
    parser.add_argument("--target", choices=("fork", "upstream"), default="fork",
                        help="upstream skips the tests of fork features (GM_SIM_TARGET)")
    parser.add_argument("--start-timeout", type=float, default=60, help="seconds for the simulator to answer")
    parser.add_argument("unittest_args", nargs="*", help="after --: passed to python -m unittest discover")
    args = parser.parse_args()

    program = os.path.abspath(args.program)
    if not os.access(program, os.X_OK):
        sys.exit(f"run_suite.py: no simulator at {program}; build it first (pio run -e display-sim)")
    if port_answers():
        sys.exit(f"run_suite.py: something already answers on port {PORT}; stop that simulator first")

    data = prepare_data(args.data)
    log_path = os.path.join(data, "sim.log")
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen")
    print(f"run_suite.py: starting {program} in {data}", flush=True)
    with open(log_path, "wb") as log:
        process = subprocess.Popen([program], cwd=data, env=env, stdin=subprocess.DEVNULL, stdout=log,
                                   stderr=subprocess.STDOUT)
    status = 1
    try:
        deadline = time.monotonic() + args.start_timeout
        while not port_answers():
            if process.poll() is not None:
                print(tail(log_path), file=sys.stderr)
                sys.exit(f"run_suite.py: the simulator ended with exit status {process.returncode} before it answered")
            if time.monotonic() > deadline:
                sys.exit(f"run_suite.py: the simulator did not answer on port {PORT} within {args.start_timeout} s")
            time.sleep(0.5)

        test_env = dict(os.environ, GM_SIM_HOST=f"127.0.0.1:{PORT}", GM_SIM_TARGET=args.target, PYTHONUTF8="1")
        command = [sys.executable, "-m", "unittest", "discover", "-s", HERE, "-p", "test_*.py", *args.unittest_args]
        status = subprocess.call(command, env=test_env)
        if process.poll() is not None:
            print(f"run_suite.py: the simulator ended during the tests (exit status {process.returncode})",
                  file=sys.stderr)
            status = status or 1
    finally:
        stop(process)
        if status != 0:
            print(f"--- last lines of {log_path} ---", file=sys.stderr)
            print(tail(log_path), file=sys.stderr)
    print(f"run_suite.py: {'passed' if status == 0 else 'FAILED'} ({args.target}); simulator log: {log_path}")
    return status


if __name__ == "__main__":
    sys.exit(main())
