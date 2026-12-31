"""A start of the wide display whose time does not come from the internet (GAGGIMATE_SIM_CLOCK_MS=-1): the start screen
stands in for a standby without a clock, and a tap on it wakes the machine."""

import simtime as time
import unittest

from drinks_boot import DrinksBootTest, gm


class NoClockTests(DrinksBootTest):
    def test_the_full_cup_waits_for_the_time_and_a_tap_wakes_the_machine(self):
        self.assert_start_shows_during_the_update()
        met, status = self.m.wait_for([gm.parse_condition("state==ready")], 60)
        self.assertTrue(met, f"the controller did not come back: {status}")
        time.sleep(3)  # without the wait for the time, standby shows well within this
        self.assertTrue(self.start_shows(), "the start screen gave way to a standby without a clock")
        self.post("/sim/tap?x=268&y=120")
        met, status = self.m.wait_for([gm.parse_condition("mode==brew")], 5)
        self.assertTrue(met, f"the tap did not wake the machine: {status}")
        self.wait_until(lambda: not self.start_shows(), 5, "the start screen did not end with the tap")


if __name__ == "__main__":
    unittest.main()
