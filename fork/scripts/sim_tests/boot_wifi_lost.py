"""A start of the display simulator whose home Wi-Fi goes off after the join (GAGGIMATE_SIM_WIFI_OFF_MS).
run_suite.py starts it and gives its output in GM_SIM_LOG."""

import os
import time
import unittest


class WifiLostTests(unittest.TestCase):
    def log(self):
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            return f.read()

    def test_the_access_point_opens_when_the_home_wifi_stays_away_and_keeps_its_channel(self):
        steps = ["Connected to ", "Home WiFi is lost", "Access point channel ", "Access Point started", "Started catchall DNS",
                 "Trying the home WiFi again", "Access point back from channel 2 to 1"]  # fmt: skip
        deadline = time.monotonic() + 150
        while steps[-1] not in self.log():
            self.assertLess(time.monotonic(), deadline, self.log())
            time.sleep(0.5)
        text = self.log()
        for step in steps:
            self.assertIn(step, text)
        self.assertEqual(sorted(steps, key=text.index), steps, text)


if __name__ == "__main__":
    unittest.main()
