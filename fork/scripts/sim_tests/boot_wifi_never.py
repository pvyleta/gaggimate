"""A start of the display simulator whose Wi-Fi never joins. run_suite.py starts it and gives its output in GM_SIM_LOG."""

import json
import os
import unittest


class NoWifiTests(unittest.TestCase):
    def test_the_controller_connects_first_and_then_the_access_point_opens(self):
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            text = f.read()
        steps = ["System info: ", "Timed out while connecting to WiFi", "Access point scan: 4 networks", "Access point channel 1\n", "Access Point started"]
        for step in steps:
            self.assertIn(step, text)
        self.assertEqual(sorted(steps, key=text.index), steps, text)

    def test_the_access_point_has_the_end_of_the_mac_address_in_its_name(self):
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            self.assertRegex(f.read(), r"SSID: +GaggiMate-1100\b")

    def test_the_device_has_its_id_without_wifi(self):
        folder = os.path.dirname(os.environ["GM_SIM_LOG"])
        with open(os.path.join(folder, "sim_data", "nvs", "identity.json"), encoding="utf-8") as f:
            self.assertIn("deviceId", json.load(f))


if __name__ == "__main__":
    unittest.main()
