"""A settings save that asks for a restart. It ends the simulator, so run_suite.py gives it a start of its own."""

import json
import os
import time
import unittest
import urllib.error
import urllib.parse
import urllib.request

BASE = f"http://{os.environ['GM_SIM_HOST']}"


class SaveAndRestartTests(unittest.TestCase):
    def test_the_save_is_answered_before_the_restart(self):
        fields = {"wifiSsid": "Home", "wifiPassword": "long enough", "setupDone": "1", "restart": "1"}
        body = urllib.parse.urlencode(fields).encode()
        with urllib.request.urlopen(f"{BASE}/api/settings", data=body, timeout=10) as response:
            settings = json.load(response)
        self.assertEqual(settings["wifiSsid"], "Home")
        self.assertTrue(settings["setupDone"])

        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            try:
                urllib.request.urlopen(f"{BASE}/api/status", timeout=2).close()
            except (urllib.error.URLError, OSError):
                return
            time.sleep(0.25)
        self.fail("no restart within 15 s of the save")


if __name__ == "__main__":
    unittest.main()
