"""What the wide display's start tests share: boot_welcome.py, boot_welcome_seen.py and boot_no_clock.py."""

import os
import struct
import sys
import time
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bench"))
import gm  # noqa: E402  (fork/scripts/bench/gm.py)

COFFEE = (0x96, 0x5C, 0x32)  # in the start screen's cup
IN_CUP = (259, 120)
QR_FRAME = (30, 14)  # cream beside the Welcome's code


BAR_ICONS = (range(300, 460), range(0, 26))  # the status bar's icons


def red_wifi_icon_shows(m):
    """Whether the wide display's status bar has its red Wi-Fi icon: the display is off the home Wi-Fi."""
    code, _headers, bmp = m.http("POST", "/sim/screenshot")
    if code != 200:
        raise AssertionError(f"POST /sim/screenshot answered {code}: {bmp[:200]!r}")
    offset, width, height, size = (struct.unpack_from("<I", bmp, 10)[0], *struct.unpack_from("<ii", bmp, 18), bmp[28] // 8)
    red = 0
    for y in BAR_ICONS[1]:
        for x in BAR_ICONS[0]:
            i = offset + (height - 1 - y if height > 0 else y) * ((size * width + 3) & ~3) + x * size
            b, g, r = bmp[i], bmp[i + 1], bmp[i + 2]
            red += r > 180 and g < 90 and b < 90
    return red > 15


class DrinksBootTest(unittest.TestCase):
    def setUp(self):
        self.m = gm.Machine(os.environ.get("GM_SIM_HOST", "127.0.0.1:8080"), timeout=10)
        self.addCleanup(self.m.close)

    def post(self, path):
        code, _headers, body = self.m.http("POST", path)
        self.assertEqual(code, 200, body[:200])
        return body

    def pixel(self, at):
        x, y = at
        bmp = self.post("/sim/screenshot")
        offset, width, height, size = (struct.unpack_from("<I", bmp, 10)[0], *struct.unpack_from("<ii", bmp, 18), bmp[28] // 8)
        i = offset + (height - 1 - y if height > 0 else y) * ((size * width + 3) & ~3) + x * size
        return bmp[i + 2], bmp[i + 1], bmp[i]

    def start_shows(self):
        return all(abs(c - w) <= 12 for c, w in zip(self.pixel(IN_CUP), COFFEE))

    def welcome_shows(self):
        return min(self.pixel(QR_FRAME)) > 190

    def assert_start_shows_during_the_update(self):
        met, status = self.m.wait_for([gm.parse_condition("state==updating")], 30)
        self.assertTrue(met, f"no controller update at start: {status}")
        self.assertTrue(self.start_shows(), "the start screen does not show during the update")

    def wait_until(self, condition, seconds, what):
        deadline = time.monotonic() + seconds
        while not condition():
            self.assertLess(time.monotonic(), deadline, what)
            time.sleep(0.2)
