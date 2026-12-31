"""A start of the display simulator whose Wi-Fi never joins. run_suite.py starts it and gives its output in GM_SIM_LOG."""

import http.client
import json
import os
import re
import simtime as time
import unittest
import urllib.request


def display_log():
    with urllib.request.urlopen(f"http://{os.environ['GM_SIM_HOST']}/api/display/log?since=0", timeout=5) as response:
        return response.read().decode("utf-8")


def get(path, host):
    connection = http.client.HTTPConnection(os.environ["GM_SIM_HOST"], timeout=5)
    try:
        connection.request("GET", path, headers={"Host": host})
        response = connection.getresponse()
        return response.status, response.getheader("Location") or response.getheader("Content-Type")
    finally:
        connection.close()


class NoWifiTests(unittest.TestCase):
    def test_a_phone_looking_for_the_internet_is_sent_to_the_web_ui(self):
        deadline = time.monotonic() + 20
        while True:
            with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
                if "Started catchall DNS" in f.read():
                    break
            self.assertLess(time.monotonic(), deadline, "the captive portal did not start")
            time.sleep(0.2)
        for path in ("/", "/generate204", "/settings"):
            self.assertEqual(get(path, "conn-service-eu-04.allawnos.com"), (302, "http://4.4.4.1/"), path)
        for host in ("4.4.4.1", "gaggimate.local"):
            self.assertEqual(get("/settings", host), (200, "text/html"), host)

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

    def test_the_display_log_holds_the_run_before_and_no_password(self):
        folder = os.path.join(os.path.dirname(os.environ["GM_SIM_LOG"]), "sim_data", "littlefs")
        deadline = time.monotonic() + 30
        while True:
            with open(os.path.join(folder, "log.txt"), encoding="utf-8") as f:
                saved = f.read()
            if "Access Point started" in saved and "Web UI:" in saved:
                break
            self.assertLess(time.monotonic(), deadline, saved)
            time.sleep(0.5)
        for text in (saved, display_log()):
            self.assertTrue(text.startswith("logged before the power-off\n"), text[:200])
            self.assertIn("Start, version", text)
            self.assertIn("Password: ***\n", text)
        with open(os.environ["GM_SIM_LOG"], encoding="utf-8", errors="replace") as f:
            password = re.search(r"  Password: (\S+)", f.read()).group(1)
        self.assertNotIn(password, saved)
        self.assertNotIn(password, display_log())


if __name__ == "__main__":
    unittest.main()
