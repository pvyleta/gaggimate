"""A start of the display simulator whose home Wi-Fi goes off after the join (GAGGIMATE_SIM_WIFI_OFF_MS).
run_suite.py starts it and gives its output in GM_SIM_LOG."""

import os
import sys
import time
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bench"))
import gm  # noqa: E402  (fork/scripts/bench/gm.py)
from drinks_boot import red_wifi_icon_shows  # noqa: E402

WIDE = os.environ.get("GM_SIM_ENV", "").startswith("display-sim-wide")


class WifiLostTests(unittest.TestCase):
    def log(self):
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            return f.read()

    def test_the_access_point_opens_when_the_home_wifi_stays_away_and_keeps_its_channel(self):
        m = gm.Machine(os.environ.get("GM_SIM_HOST", "127.0.0.1:8080"), timeout=10)
        self.addCleanup(m.close)
        icon = []  # (seconds, red) at each change of the wide display's Wi-Fi icon
        began = time.monotonic()
        steps = ["Connected to ", "Home WiFi is lost", "Access point channel ", "Access Point started", "Started catchall DNS",
                 "Trying the home WiFi again", "Access point back from channel 2 to 1"]  # fmt: skip
        deadline = time.monotonic() + 150
        while steps[-1] not in self.log():
            self.assertLess(time.monotonic(), deadline, self.log())
            if WIDE:
                red = red_wifi_icon_shows(m)
                if not icon or icon[-1][1] != red:
                    icon.append((round(time.monotonic() - began), red))
            time.sleep(0.5)
        text = self.log()
        for step in steps:
            self.assertIn(step, text)
        self.assertEqual(sorted(steps, key=text.index), steps, text)
        if WIDE:  # white while joined, red from the loss on: the home Wi-Fi never comes back here
            self.assertEqual([red for _at, red in icon], [False, True], icon)
            self.assertLess(icon[1][0], 30, icon)

if __name__ == "__main__":
    unittest.main()
