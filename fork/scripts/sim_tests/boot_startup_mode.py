"""What only a start of the display simulator shows. run_suite.py starts a second simulator for these, with a startup mode
of Brew stored beforehand. Fork only: run_suite.py skips them for upstream.
"""

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bench"))
import gm  # noqa: E402  (fork/scripts/bench/gm.py)


class StartupModeHoldTests(unittest.TestCase):
    """GM_CONTROLLER_SLOTS: the startup mode waits until the controller update at start has decided
    (firmware-update.md 8.3), so that the update finds the machine in Standby."""

    def test_a_startup_mode_of_brew_waits_for_the_controller_check(self):
        m = gm.Machine(os.environ.get("GM_SIM_HOST", "127.0.0.1:8080"), timeout=10)
        try:
            met, status = m.wait_for([gm.parse_condition("mode==brew")], 30)
            self.assertTrue(met, f"the startup mode was never applied: {status}")
            code, _headers, body = m.http("GET", "/api/controller/log?since=0")
            self.assertEqual(code, 200, body[:200])
        finally:
            m.close()
        text = body.decode("utf-8", errors="replace")
        steps = ["Brew waits until the controller check has decided", "the controller verified the image",
                 "switching to Brew"]
        for step in steps:
            self.assertIn(step, text)
        self.assertEqual(sorted(steps, key=text.index), steps, text)


if __name__ == "__main__":
    unittest.main()
