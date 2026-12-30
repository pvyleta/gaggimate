"""A start of the display simulator that joins a home Wi-Fi on which nothing answers (GAGGIMATE_SIM_WIFI_DEAF_MS).
run_suite.py starts it and gives its output in GM_SIM_LOG."""

import os
import simtime as time
import unittest

from boot_wifi_back import WIDE, gm, wifi_icon


class WifiDeafTests(unittest.TestCase):
    def log(self):
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            return f.read()

    def test_the_access_point_opens_when_the_home_wifi_does_not_answer(self):
        steps = ["Connected to ", "Home WiFi does not answer", "Access point channel ", "Access Point started"]
        deadline = time.monotonic() + 230  # the 3 minutes of questions, and the search for a channel
        while steps[-1] not in self.log():
            self.assertLess(time.monotonic(), deadline, self.log())
            time.sleep(0.5)
        text = self.log()
        self.assertEqual(sorted(steps, key=text.index), steps, text)
        self.assertNotIn("Home WiFi is lost", text)
        if WIDE:
            machine = gm.Machine(os.environ.get("GM_SIM_HOST", "127.0.0.1:8080"), timeout=10)
            self.addCleanup(machine.close)
            deadline = time.monotonic() + 10
            while wifi_icon(machine) != "blue":
                self.assertLess(time.monotonic(), deadline, "no blue Wi-Fi icon")
                time.sleep(0.5)


if __name__ == "__main__":
    unittest.main()
