"""A first start of the wide display: the start screen, then the Welcome, whose Continue is remembered (#547)."""

import json
import os
import unittest

from drinks_boot import DrinksBootTest


class WelcomeTests(DrinksBootTest):
    def test_the_welcome_follows_the_start_screen_and_continue_is_remembered(self):
        self.assert_start_shows_during_the_update()
        self.wait_until(self.welcome_shows, 60, "no Welcome after the start")
        self.post("/sim/tap?x=385&y=166")  # Continue
        self.wait_until(lambda: not self.welcome_shows(), 5, "Continue did not end the Welcome")
        stored = os.path.join(os.path.dirname(os.environ["GM_SIM_LOG"]), "sim_data", "nvs", "controller.json")

        def remembered():
            with open(stored, encoding="utf-8") as f:
                try:
                    return "welcome_ok" in json.load(f)
                except json.JSONDecodeError:
                    return False  # read while the simulator was writing it

        self.wait_until(remembered, 8, "Continue was not stored")


if __name__ == "__main__":
    unittest.main()
