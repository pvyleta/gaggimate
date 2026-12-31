"""A start of the display simulator whose home Wi-Fi comes on after the access point has opened (GAGGIMATE_SIM_WIFI_ON_MS).
run_suite.py starts it and gives its output in GM_SIM_LOG."""

import os
import struct
import sys
import simtime as time
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bench"))
import gm  # noqa: E402  (fork/scripts/bench/gm.py)

WIDE = os.environ.get("GM_SIM_ENV", "").startswith("display-sim-wide")
BAR_ICONS = (range(300, 460), range(0, 26))


def wifi_icon(machine):
    """The colour of the Wi-Fi icon in the status bar: "red", "blue" or None."""
    code, _headers, bmp = machine.http("POST", "/sim/screenshot")
    if code != 200:
        raise AssertionError(bmp[:200])
    offset, width, height, size = (struct.unpack_from("<I", bmp, 10)[0], *struct.unpack_from("<ii", bmp, 18), bmp[28] // 8)
    red = blue = 0
    for y in BAR_ICONS[1]:
        for x in BAR_ICONS[0]:
            i = offset + (height - 1 - y if height > 0 else y) * ((size * width + 3) & ~3) + x * size
            b, g, r = bmp[i], bmp[i + 1], bmp[i + 2]
            red += r > 180 and g < 90 and b < 90
            blue += b > 180 and r < 110 and g < 190
    return "red" if red > 15 else "blue" if blue > 15 else None


class WifiBackTests(unittest.TestCase):
    def setUp(self):
        self.m = gm.Machine(os.environ.get("GM_SIM_HOST", "127.0.0.1:8080"), timeout=10)
        self.addCleanup(self.m.close)

    def log(self):
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            return f.read()

    def wait_until(self, condition, seconds, what):
        deadline = time.monotonic() + seconds
        while not condition():
            self.assertLess(time.monotonic(), deadline, what)
            time.sleep(0.2)

    def test_the_display_goes_from_its_own_network_to_the_home_wifi_without_a_restart(self):
        self.assertIn("Access Point started", self.log())
        if WIDE:
            self.wait_until(lambda: wifi_icon(self.m) == "blue", 20, "no blue Wi-Fi icon on its own network")
        self.wait_until(lambda: "Home WiFi is back" in self.log(), 60, "the home Wi-Fi was not tried again")
        self.wait_until(lambda: "Connected to " in self.log(), 5, "not joined")
        self.assertEqual(self.log().count("Access Point started"), 1)
        if WIDE:
            self.wait_until(lambda: wifi_icon(self.m) is None, 5, "the blue Wi-Fi icon stayed on the home Wi-Fi")
        self.assertEqual(self.m.http("GET", "/api/status")[0], 200)


if __name__ == "__main__":
    unittest.main()
