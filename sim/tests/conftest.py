import os
import subprocess
import time
import urllib.error
import urllib.request

import pytest

from sim_client import MODES, SimClient, process_active

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DEFAULT_HOST = "127.0.0.1:8080"  # the simulator maps the firmware's port 80 to 8080


def pytest_addoption(parser):
    parser.addoption("--sim-host", help="test a simulator that is already running there, e.g. 127.0.0.1:8080, "
                     "instead of starting the one PlatformIO built")


def answers(host):
    try:
        with urllib.request.urlopen(f"http://{host}/api/status", timeout=1) as response:
            return response.status == 200
    except (urllib.error.URLError, OSError):
        return False


def log_tail(path, lines=40):
    with open(path, encoding="utf-8", errors="replace") as f:
        return "".join(f.readlines()[-lines:])


@pytest.fixture(scope="session")
def sim_host(request, tmp_path_factory):
    """The simulator under test. Unless --sim-host names one, the display-sim build is started in an empty folder, so
    that it begins on a fresh sim_data/ (the Default profile, no shots), and stopped after the last test."""
    host = request.config.getoption("--sim-host")
    if host:
        yield host
        return

    workspace = os.environ.get("PLATFORMIO_WORKSPACE_DIR") or os.path.join(ROOT, ".pio")
    program = os.path.join(workspace, "build", "display-sim", "program")
    if not os.access(program, os.X_OK):
        pytest.exit(f"no simulator at {program}: build it with `pio run -e display-sim`", returncode=2)
    if answers(DEFAULT_HOST):
        pytest.exit(f"something already answers on {DEFAULT_HOST}: stop it, or test it with --sim-host", returncode=2)

    folder = tmp_path_factory.mktemp("sim")
    log_path = folder / "sim.log"
    env = dict(os.environ)
    env.setdefault("SDL_VIDEODRIVER", "offscreen")
    with open(log_path, "wb") as log:
        process = subprocess.Popen([program], cwd=folder, env=env, stdin=subprocess.DEVNULL, stdout=log,
                                   stderr=subprocess.STDOUT)
    try:
        deadline = time.monotonic() + 60
        while not answers(DEFAULT_HOST):
            if process.poll() is not None:
                pytest.exit(f"the simulator exited with {process.returncode} at start:\n{log_tail(log_path)}", 2)
            if time.monotonic() > deadline:
                pytest.exit(f"the simulator did not answer within 60 s:\n{log_tail(log_path)}", 2)
            time.sleep(0.5)
        yield DEFAULT_HOST
        assert process.poll() is None, f"the simulator exited with {process.returncode}:\n{log_tail(log_path)}"
    finally:
        process.terminate()
        try:
            process.wait(5)
        except subprocess.TimeoutExpired:
            process.kill()


@pytest.fixture
def sim(sim_host):
    """A WebSocket client per test. The test starts with the system ready, and the simulator is put back into
    Standby with no process after it."""
    client = SimClient(sim_host)
    try:
        client.wait_until(lambda s: s["sys"]["s"] == "ready", 20, "the simulator is ready")
        yield client
        if process_active(client.full_status()):
            client.send({"tp": "req:process:deactivate"})
            client.wait_until(lambda s: not process_active(s), 10, "the process stops")
        client.send({"tp": "req:process:clear"})
        if client.status["m"] != MODES["standby"]:
            client.set_mode("standby")
    finally:
        client.close()
