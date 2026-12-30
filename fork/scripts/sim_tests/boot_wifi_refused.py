"""A start of the display simulator whose home Wi-Fi comes on after the access point has opened, but answers nothing
(GAGGIMATE_SIM_WIFI_ON_MS and _DEAF_MS). run_suite.py starts it and gives its output in GM_SIM_LOG."""

import os
import simtime as time
import unittest


class WifiRefusedTests(unittest.TestCase):
    def log(self):
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            return f.read()

    def test_the_access_point_stays_open_when_the_home_wifi_does_not_answer(self):
        steps = ["Access Point started", "Trying the home WiFi again", "Home WiFi joined, but it does not answer",
                 "Access point back from channel 2 to 1"]  # fmt: skip
        deadline = time.monotonic() + 90
        while steps[-1] not in self.log():
            self.assertLess(time.monotonic(), deadline, self.log())
            time.sleep(0.5)
        text = self.log()
        self.assertEqual(sorted(steps, key=text.index), steps, text)
        self.assertNotIn("Home WiFi is back", text)


if __name__ == "__main__":
    unittest.main()
