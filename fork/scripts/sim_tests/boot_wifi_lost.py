"""A start of the display simulator whose home Wi-Fi goes off after the join (GAGGIMATE_SIM_WIFI_OFF_MS).
run_suite.py starts it and gives its output in GM_SIM_LOG."""

import os
import simtime as time
import unittest

from boot_wifi_back import WIDE, gm, wifi_icon


class WifiLostTests(unittest.TestCase):
    def log(self):
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            return f.read()

    def test_the_access_point_opens_when_the_home_wifi_stays_away_and_keeps_its_channel(self):
        steps = ["Connected to ", "Home WiFi is lost", "Access point channel ", "Access Point started", "Started catchall DNS",
                 "Trying the home WiFi again", "Access point back from channel 2 to 1"]  # fmt: skip
        if WIDE:
            machine = gm.Machine(os.environ.get("GM_SIM_HOST", "127.0.0.1:8080"), timeout=10)
            self.addCleanup(machine.close)
            for colour in "red", "blue":
                deadline = time.monotonic() + 100
                while wifi_icon(machine) != colour:
                    self.assertLess(time.monotonic(), deadline, f"no {colour} Wi-Fi icon")
                    time.sleep(0.5)
                self.assertEqual("Access Point started" in self.log(), colour == "blue", self.log())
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
