"""The simulator's clock for the tests: the PC's, or $GAGGIMATE_SIM_SPEED times as fast (sim/platform/sim_clock.h).

A test imports it in place of `time` (`import simtime as time`), so that every wait and every limit in it is in the
simulator's seconds. What measures the PC, such as an HTTP call's timeout, stays in real seconds.
"""

import os
import time as real

SPEED = float(os.environ.get("GAGGIMATE_SIM_SPEED") or 1)


def monotonic():
    return real.monotonic() * SPEED


def sleep(seconds):
    real.sleep(seconds / SPEED)


def use_in(gm):
    """Make gm.py (fork/scripts/bench/gm.py) wait by this clock too: it is written for the real machine."""
    receive = gm.Machine.receive
    gm.time = _GmTime()
    gm.Machine.receive = lambda machine, timeout: receive(machine, timeout / SPEED)


class _GmTime:
    """The `time` module with this clock's monotonic() and sleep()."""

    monotonic = staticmethod(monotonic)
    sleep = staticmethod(sleep)

    def __getattr__(self, name):
        return getattr(real, name)
