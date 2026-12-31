"""The simulator's clock for the tests (sim/platform/sim_clock.h). A test imports it in place of `time`:
`import simtime as time`.

run_suite.py starts a simulator whose clock stands still until a test waits here, and then moves by exactly that wait. So
a test takes only the time the PC needs to compute it, and a slow PC does not change what it sees. Without start(), as
for a simulator that was started by hand or upstream's, the clock is the PC's.
"""

import select
import socket
import time as real

HTTP_S = 0.02  # what an HTTP call takes on the mocked clock, so that a loop of calls comes to an end
_clock = None


class _Clock:
    def __init__(self):
        self.mine, self.simulators = socket.socketpair()
        self.mine.settimeout(120)  # of the PC's: for a simulator that hangs
        self.now_us = 0

    def run(self, seconds, until_message=False):
        """Let the simulator run for so long, or until it has sent a WebSocket message."""
        us = max(0, round(seconds * 1_000_000))
        try:
            self.mine.sendall(b"run %d %d\n" % (us, until_message))
            answer = b""
            while not answer.endswith(b"\n"):
                part = self.mine.recv(64)
                if not part:
                    raise ConnectionResetError
                answer += part
            self.now_us = int(answer)
        except TimeoutError:
            raise RuntimeError("the simulator's clock did not answer for 120 s") from None
        except (ConnectionError, BrokenPipeError):  # the simulator has ended: time goes on for whoever waits
            self.now_us += us


def start():
    """Mock the clock of the simulator that is started next. Returns the socket to hand over to it."""
    global _clock
    _clock = _Clock()
    return _clock.simulators


def started():
    """The simulator has its end of the socket: without ours of it, its end shows as the end of the simulator."""
    _clock.simulators.close()


def monotonic():
    return _clock.now_us / 1_000_000 if _clock else real.monotonic()


def sleep(seconds):
    if _clock:
        _clock.run(seconds)
    else:
        real.sleep(seconds)


def use_in(gm):
    """Make gm.py (fork/scripts/bench/gm.py) wait by the mocked clock too: it is written for the real machine."""
    real_receive, real_http = gm.Machine.receive, gm.Machine.http

    def receive(machine, timeout):
        deadline = monotonic() + timeout
        while True:
            if select.select([machine._socket()], [], [], 0)[0]:
                return real_receive(machine, 10)
            if monotonic() >= deadline:
                return None
            _clock.run(deadline - monotonic(), until_message=True)

    def http(machine, *args, **kwargs):
        try:
            return real_http(machine, *args, **kwargs)
        finally:
            _clock.run(HTTP_S)

    gm.time = _GmTime()
    gm.Machine.receive = receive
    gm.Machine.http = http


class _GmTime:
    """The `time` module with this clock's monotonic() and sleep()."""

    monotonic = staticmethod(monotonic)
    sleep = staticmethod(sleep)

    def __getattr__(self, name):
        return getattr(real, name)
