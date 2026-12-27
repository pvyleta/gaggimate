"""A start of the wide display after Continue on the Welcome, the web's setup not done: no Welcome (#547)."""

import unittest

from drinks_boot import DrinksBootTest


class WelcomeSeenTests(DrinksBootTest):
    def test_the_start_screen_stays_through_the_update_and_standby_follows(self):
        self.assert_start_shows_during_the_update()
        self.wait_until(lambda: not self.start_shows(), 60, "the start screen never ended")
        self.assertFalse(self.welcome_shows(), "the Welcome came back")
        _code, _headers, body = self.m.http("GET", "/sim/screen")
        self.assertIn("screen=1 covered=1", body.decode(), "standby does not follow")


if __name__ == "__main__":
    unittest.main()
