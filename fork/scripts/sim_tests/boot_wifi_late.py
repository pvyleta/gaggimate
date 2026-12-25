"""A start of the display simulator whose Wi-Fi takes 15 s to join. run_suite.py starts it and gives its output in GM_SIM_LOG."""

import os
import unittest


class LateWifiTests(unittest.TestCase):
    def test_a_slow_join_does_not_hold_up_the_controller_and_opens_no_access_point(self):
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            text = f.read()
        steps = ["Still connecting to WiFi", "System info: ", "Connected to "]
        for step in steps:
            self.assertIn(step, text)
        self.assertEqual(sorted(steps, key=text.index), steps, text)
        self.assertNotIn("Access Point started", text)


if __name__ == "__main__":
    unittest.main()
