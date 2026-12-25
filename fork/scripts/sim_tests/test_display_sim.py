"""Black-box tests of the display firmware, run against upstream's desktop simulator (display-sim, sim/README.md).

They talk to the simulator the way the web UI and fork/scripts/bench/gm.py talk to the module: HTTP and the /ws WebSocket.
The controller behind the simulator is upstream's mock (sim/comms/MockController.cpp), which runs on the PC's clock, so
the tests check what happens and ranges, never exact readings.

Two kinds of test (T-85):
  - Upstream behaviour, the default: it must hold on upstream's firmware and on the fork's alike. A failure on the fork
    that does not happen on upstream is a regression the fork brought in.
  - Fork features, marked @fork_only: skipped when GM_SIM_TARGET=upstream.

Run them with fork/scripts/sim.sh test (a fresh simulator, then these tests), or fork/scripts/sim.sh test --upstream for the same
tests against upstream's firmware. fork/scripts/sim_tests/run_suite.py starts the simulator that PlatformIO built and runs
these tests against it; against a simulator that already runs, run unittest in this folder. The environment says
where and what:
  GM_SIM_HOST     the simulator, default 127.0.0.1:8080
  GM_SIM_TARGET   fork (default) or upstream

Each test leaves the simulator in Standby with no process, and removes what it created.
"""

import gzip
import json
import os
import re
import socket
import struct
import subprocess
import sys
import time
import unittest
import urllib.request
import uuid

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bench"))
import gm  # noqa: E402  (fork/scripts/bench/gm.py)

HOST = os.environ.get("GM_SIM_HOST", "127.0.0.1:8080")
TARGET = os.environ.get("GM_SIM_TARGET", "fork")
if TARGET not in ("fork", "upstream"):
    raise SystemExit(f"GM_SIM_TARGET must be fork or upstream, not {TARGET!r}")

fork_only = unittest.skipIf(TARGET == "upstream", "a fork feature, not in upstream's firmware")

# The Default profile the firmware creates on a fresh start: 93 C, a pressure ramp, about 28 s (sim_data/ empty).
DEFAULT_PROFILE_LABEL = "Default"
# The mock controller reaches its target in a few seconds; this is generous for a busy PC.
HEAT_TIMEOUT_S = 60
# The Default profile runs about 28 s in the simulator; a busy PC slows the loop that drives it.
BREW_TIMEOUT_S = 120


def condition(text):
    return gm.parse_condition(text)


class SimTestCase(unittest.TestCase):
    """One WebSocket per test, and the simulator put back into Standby with no process after it."""

    def setUp(self):
        self.m = gm.Machine(HOST, timeout=10)
        # The fork's simulator updates its stand-in controller at start, and reads "updating" for a few seconds of it.
        met, status = self.m.wait_for([condition("state==ready")], 20)
        self.assertTrue(met, f"the simulator is not ready: {status}")

    def tearDown(self):
        try:
            status = self.m.status()
            if gm._process_active(status):
                self.m.send({"tp": "req:process:deactivate"})
                self.m.wait_for([condition("process.active==false")], 10)
            self.m.send({"tp": "req:process:clear"})
            if status.get("mode") != "standby":
                gm.set_mode(self.m, "standby")
        finally:
            self.m.close()

    # --- helpers ------------------------------------------------------------------------------------------------------

    def wait(self, conditions, timeout, what):
        met, status = self.m.wait_for([condition(c) for c in conditions], timeout)
        self.assertTrue(met, f"{what}: {' and '.join(conditions)} did not hold within {timeout} s; status {status}")
        return status

    def next_event(self, tp, timeout, match=None):
        """The first event of type tp (that `match` accepts) since the last self.m.events.clear(), waiting for it if
        need be, or a test failure. gm.Machine keeps the last 50 events."""
        deadline = time.monotonic() + timeout
        while True:
            for event in self.m.events:
                if event.get("tp") == tp and (match is None or match(event)):
                    return event
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                self.fail(f"no {tp} within {timeout} s")
            self.m.receive(min(remaining, 0.5))

    def get_json(self, path):
        status, _headers, body = self.m.http("GET", path)
        self.assertEqual(status, 200, f"GET {path}: {body[:200]!r}")
        return json.loads(body)

    def profiles(self):
        reply = self.m.request("req:profiles:list", timeout=10)
        return reply.get("profiles") or []

    def default_profile(self):
        found = [p for p in self.profiles() if p.get("label") == DEFAULT_PROFILE_LABEL]
        self.assertTrue(found, "no Default profile")
        return found[0]

    def select_profile(self, profile_id):
        reply = self.m.request("req:profiles:select", {"id": profile_id}, timeout=10)
        self.assertFalse(reply.get("error"), reply)
        self.wait([f"profile_id=={profile_id}"], 10, "the selected profile shows in the status")

    def brew_mode(self):
        """Brew mode, once the status shows its target temperature (it comes in the other half of the status)."""
        gm.set_mode(self.m, "brew")
        return self.wait(["target_temp>80"], 10, "brew mode sets the profile's temperature")["target_temp"]

    def heat_for_brew(self):
        target = self.brew_mode()
        self.wait([f"temp>={target - 2}"], HEAT_TIMEOUT_S, "heating to the brew temperature")
        return target

    def newest_shot_ids(self):
        status, _headers, body = self.m.http("GET", "/api/history/recent.bin?limit=20")
        if status == 404:
            return []  # no history yet
        self.assertEqual(status, 200)
        return [entry["id"] for entry in gm.parse_index(body)]


# ---------------------------------------------------------------------------------------------------------------------
# Upstream behaviour
# ---------------------------------------------------------------------------------------------------------------------

class WebServerTests(SimTestCase):
    def test_web_ui_and_its_assets_are_served(self):
        status, headers, body = self.m.http("GET", "/")
        self.assertEqual(status, 200)
        if body[:2] == b"\x1f\x8b" or headers.get("Content-Encoding") == "gzip":
            body = gzip.decompress(body)
        page = body.decode("utf-8", errors="replace")
        self.assertIn("<html", page.lower())
        assets = re.findall(r'(?:src|href)="(/[^"]+\.(?:js|css))"', page)
        self.assertTrue(assets, "the page names no scripts or style sheets")
        for asset in assets:
            with self.subTest(asset=asset):
                asset_status, _h, asset_body = self.m.http("GET", asset)
                self.assertEqual(asset_status, 200)
                self.assertGreater(len(asset_body), 0)

    def test_status_endpoint(self):
        status = self.get_json("/api/status")
        for key in ("mode", "tt", "ct"):
            self.assertIn(key, status)
        self.assertEqual(status["mode"], gm.MODES["standby"])

    def test_settings_endpoint(self):
        settings = self.get_json("/api/settings")
        for key in ("targetSteamTemp", "targetWaterTemp", "wifiSsid"):
            self.assertIn(key, settings)


class ModeTests(SimTestCase):
    def test_every_mode_shows_in_the_status(self):
        for name in ("brew", "steam", "water", "standby"):
            with self.subTest(mode=name):
                status = gm.set_mode(self.m, name)
                self.assertEqual(status["mode"], name)

    def test_brew_mode_heats_to_the_profile_temperature(self):
        target = self.heat_for_brew()
        status = self.m.status()
        self.assertLess(abs(status["temp"] - target), 5, status)

    def test_standby_drops_the_target_temperature(self):
        self.heat_for_brew()
        gm.set_mode(self.m, "standby")
        self.wait(["target_temp==0"], 10, "standby turns the heater's target off")

    def test_raise_and_lower_the_brew_temperature(self):
        before = self.brew_mode()
        self.m.send({"tp": "req:raise-temp"})
        try:
            self.wait([f"target_temp=={before + 1}"], 10, "raise-temp adds 1 C")
        finally:
            self.m.send({"tp": "req:lower-temp"})
        self.wait([f"target_temp=={before}"], 10, "lower-temp takes it off again")


class BrewTests(SimTestCase):
    def test_a_brew_runs_the_profile_to_its_end_and_saves_the_shot(self):
        profile = self.default_profile()
        self.select_profile(profile["id"])
        target = self.heat_for_brew()
        before = set(self.newest_shot_ids())

        self.m.events.clear()
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        status = self.wait(["process.active==true"], 10, "the brew starts")
        self.assertEqual(status["process"].get("stage"), "brew")
        started = time.monotonic()
        self.wait(["pressure>3"], 30, "the pump builds pressure")
        status = self.wait(["process.active==false"], BREW_TIMEOUT_S, "the brew ends by itself")
        elapsed = time.monotonic() - started
        self.assertEqual((status.get("process") or {}).get("phase"), "Finished", status)
        self.assertGreater(elapsed, 15)

        saved = self.next_event("evt:history-shot-saved", 30)
        shot_id = int(saved["id"])
        self.assertNotIn(shot_id, before)
        self.assertIn(shot_id, self.newest_shot_ids())

        header, samples = gm.fetch_shot(self.m, shot_id)
        self.assertEqual(header["profile_id"], profile["id"])
        self.assertFalse(header["incomplete"], header)
        self.assertGreater(header["duration_s"], 15)
        self.assertGreater(len(samples), 50)
        pressures = [s["pressure"] for s in samples if "pressure" in s]
        temps = [s["temp"] for s in samples if "temp" in s]
        self.assertTrue(pressures and temps, samples[:2])
        self.assertTrue(6 <= max(pressures) <= 12.5, f"peak pressure {max(pressures)}")
        self.assertLess(abs(sum(temps) / len(temps) - target), 5)

    def test_a_brew_stopped_early_ends_at_once(self):
        self.select_profile(self.default_profile()["id"])
        self.heat_for_brew()
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        self.wait(["process.active==true"], 10, "the brew starts")
        self.m.pump(3)
        self.m.send({"tp": "req:process:deactivate"})
        status = self.wait(["process.active==false"], 5, "the brew stops when asked")
        self.assertNotEqual((status.get("process") or {}).get("phase"), "Finished")
        self.m.send({"tp": "req:process:clear"})
        self.wait(["pump_power==0"], 10, "the pump goes off")

    def test_standby_ends_a_running_brew(self):
        self.select_profile(self.default_profile()["id"])
        self.heat_for_brew()
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        self.wait(["process.active==true"], 10, "the brew starts")
        self.m.pump(2)
        gm.set_mode(self.m, "standby")
        self.wait(["pump_power==0"], 10, "the pump goes off in standby")

    def test_a_flush_runs_and_stops(self):
        self.brew_mode()
        self.m.send({"tp": "req:flush:start"})
        status = self.wait(["process.active==true"], 10, "the flush starts")
        self.assertTrue(status["process"].get("utility"), status)
        self.m.send({"tp": "req:process:deactivate"})
        self.wait(["process.active==false"], 10, "the flush stops")


class ProfileTests(SimTestCase):
    def test_save_select_and_delete_a_profile(self):
        default = self.default_profile()
        loaded = self.m.request("req:profiles:load", {"id": default["id"]}, timeout=10).get("profile")
        self.assertIsInstance(loaded, dict)
        copy = {k: v for k, v in loaded.items() if k not in ("id", "selected", "favorite")}
        label = f"sim-test {uuid.uuid4().hex[:6]}"
        copy["label"] = label

        saved = self.m.request("req:profiles:save", {"profile": copy}, timeout=10)
        self.assertFalse(saved.get("error"), saved)
        new_id = (saved.get("profile") or {}).get("id")
        self.assertTrue(new_id, saved)
        try:
            self.assertIn(new_id, [p["id"] for p in self.profiles()])
            back = self.m.request("req:profiles:load", {"id": new_id}, timeout=10).get("profile")
            self.assertEqual(back["label"], label)
            self.assertEqual(back.get("phases"), loaded.get("phases"))

            self.select_profile(new_id)
            self.assertEqual(self.m.status()["profile"], label)
        finally:
            self.select_profile(default["id"])
            reply = self.m.request("req:profiles:delete", {"id": new_id}, timeout=10)
        self.assertFalse(reply.get("error"), reply)
        self.assertNotIn(new_id, [p["id"] for p in self.profiles()])

    def test_the_utility_profiles_are_there(self):
        ids = {p["id"] for p in self.profiles()}
        self.assertTrue({"flush", "descale"} <= ids, ids)


class SettingsTests(SimTestCase):
    def test_a_setting_survives_a_round_trip(self):
        before = self.get_json("/api/settings")["targetSteamTemp"]
        changed = before - 1 if before > 130 else before + 1
        try:
            status, _h, body = self.m.http("POST", "/api/settings", form={"targetSteamTemp": changed})
            self.assertEqual(status, 200, body[:200])
            self.assertEqual(self.get_json("/api/settings")["targetSteamTemp"], changed)
        finally:
            self.m.http("POST", "/api/settings", form={"targetSteamTemp": before})
        self.assertEqual(self.get_json("/api/settings")["targetSteamTemp"], before)


class MachineProfileCase(SimTestCase):
    """Helpers for the machine profile endpoint, /api/machine-profiles; no tests of its own."""

    def builtin(self):
        listed = self.get_json("/api/machine-profiles")
        self.assertIsInstance(listed, list)
        self.assertTrue(listed, "no machine profiles at all")
        first = listed[0]["id"]
        return self.get_json(f"/api/machine-profiles?id={first}")

    def save(self, profile):
        return self.m.http("POST", "/api/machine-profiles", form={"profile": json.dumps(profile)})

    def custom_copy(self, **extra):
        profile = self.builtin()
        profile.update(id=f"sim-test-{uuid.uuid4().hex[:6]}", name="Sim test", revision=1, **extra)
        return profile

    def delete(self, profile_id):
        self.m.http("DELETE", f"/api/machine-profiles?id={profile_id}")


class MachineProfileTests(MachineProfileCase):
    def test_save_load_and_delete_a_machine_profile(self):
        profile = self.custom_copy()
        status, _h, body = self.save(profile)
        self.assertEqual(status, 200, body[:300])
        try:
            back = self.get_json(f"/api/machine-profiles?id={profile['id']}")
            self.assertEqual(back["name"], "Sim test")
            self.assertEqual(back["settings"], profile["settings"])
        finally:
            self.delete(profile["id"])
        status, _h, _body = self.m.http("GET", f"/api/machine-profiles?id={profile['id']}")
        self.assertEqual(status, 404)

    def test_an_unknown_machine_profile_property_is_refused(self):
        status, _h, body = self.save(self.custom_copy(noSuchProperty=1))
        self.assertEqual(status, 400, body[:300])


# ---------------------------------------------------------------------------------------------------------------------
# Fork features
# ---------------------------------------------------------------------------------------------------------------------

@fork_only
class HeaterWattageTests(MachineProfileCase):
    """T-26: a machine profile carries the heater's wattage, 300 to 1500 W, for the autotune (MachineProfiles.cpp)."""

    def test_the_heater_wattage_is_kept(self):
        profile = self.custom_copy(heaterWattage=1360)
        status, _h, body = self.save(profile)
        self.assertEqual(status, 200, body[:300])
        try:
            self.assertEqual(self.get_json(f"/api/machine-profiles?id={profile['id']}")["heaterWattage"], 1360)
        finally:
            self.delete(profile["id"])

    def test_a_heater_wattage_out_of_range_is_refused(self):
        for watts in (299, 1501, "1360"):
            with self.subTest(watts=watts):
                profile = self.custom_copy(heaterWattage=watts)
                status, _h, body = self.save(profile)
                if status == 200:
                    self.delete(profile["id"])
                self.assertEqual(status, 400, body[:300])
                self.assertIn("heater wattage", body.decode().lower())


@fork_only
class InstallByTagTests(SimTestCase):
    """GM_OTA_INSTALL_TAG: req:ota-start with a tag installs that release of the fork or nothing (WebUIPlugin.cpp).
    The simulator's GitHubOTA stub downloads nothing and reports the phases (sim/web/GitHubOTA.h)."""

    TAG = "v1.10.0-g1a2b3c4"

    def start(self, tag):
        rid = uuid.uuid4().hex[:12]
        self.m.events.clear()
        self.m.send({"tp": "req:ota-start", "tag": tag, "rid": rid})
        return rid

    def refusal(self, rid):
        return self.next_event("evt:ota-refused", 10, match=lambda e: e.get("rid") == rid)

    def test_the_module_says_it_installs_by_tag(self):
        # res:ota-settings carries no request id, so it is read as an event.
        self.m.events.clear()
        self.m.send({"tp": "req:ota-settings"})
        settings = self.next_event("res:ota-settings", 10)
        self.assertIs(settings.get("installTag"), True, settings)

    def test_a_tag_that_would_leave_the_download_url_is_refused(self):
        for tag in ("v1.10.0-g1a2b3c4/../x", "..", "v1.10.0-g1a2b3c4?x=1", "v1.10.0 "):
            with self.subTest(tag=tag):
                event = self.refusal(self.start(tag))
                self.assertEqual(event["tag"], tag)
                self.assertIn("download URL", event["reason"])

    def test_outside_standby_the_install_is_refused(self):
        self.brew_mode()
        event = self.refusal(self.start(self.TAG))
        self.assertIn("Standby", event["reason"])
        self.assertEqual(self.m.status()["mode"], "brew")

    def test_in_standby_the_named_release_is_installed(self):
        self.start(self.TAG)
        finished = self.next_event("evt:ota-progress", 15, match=lambda e: e.get("phase") == gm.OTA_PHASE_FINISHED)
        self.assertEqual(finished["phase"], gm.OTA_PHASE_FINISHED)
        self.assertFalse([e for e in self.m.events if e.get("tp") == "evt:ota-refused"])
        # The claim is given back: a second install is taken, not refused as "another update is under way".
        self.m.pump(1)
        self.start(self.TAG)
        self.next_event("evt:ota-progress", 15, match=lambda e: e.get("phase") == gm.OTA_PHASE_FINISHED)

    def test_an_install_during_a_brew_is_refused_and_the_brew_runs_on(self):
        self.select_profile(self.default_profile()["id"])
        self.heat_for_brew()
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        self.wait(["process.active==true"], 10, "the brew starts")
        self.refusal(self.start(self.TAG))
        self.assertTrue(gm._process_active(self.m.status()))


@fork_only
class UpdateButtonsTests(SimTestCase):
    """#165: the web UI greys its Update buttons while the module would refuse the update (OtaStartGate.h). Its rule,
    web/src/utils/updateBlock.js (tested in web/test/update-block.test.js), reads two fields of the merged evt:status:
    process.a, a process runs, and sys.s, "updating" or "autotuning". The simulator runs without Node, so this test checks
    that those fields say what the rule needs, and the buttons come back, through a brew."""

    def blocking_fields(self):
        """(process.a, sys.s) as the module sent them, merged as the web UI merges them."""
        sent = self.m.raw_status
        return (sent.get("process") or {}).get("a"), (sent.get("sys") or {}).get("s")

    def assert_not_blocked(self, what):
        active, state = self.blocking_fields()
        self.assertFalse(active, what)
        self.assertEqual(state, "ready", what)

    def test_the_update_buttons_are_grey_during_a_brew_and_back_after_it(self):
        # The simulator updates its stand-in controller at start: the status reads "updating" until that is done.
        self.wait(["state==ready"], 30, "the update at start ends")
        self.assert_not_blocked("an idle machine leaves the buttons on")
        self.select_profile(self.default_profile()["id"])
        self.heat_for_brew()
        self.assert_not_blocked("brew mode without a shot leaves the buttons on")
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        self.wait(["process.active==true"], 10, "the brew starts")
        self.assertEqual(self.blocking_fields()[0], 1, "a running shot greys the buttons")
        self.m.send({"tp": "req:process:deactivate"})
        self.wait(["process.active==false"], 10, "the brew stops")
        self.m.pump(1)
        self.assert_not_blocked("the buttons come back after the shot")

    def test_the_ota_settings_say_what_the_banner_reads(self):
        # updateGreyReason() takes these from res:ota-settings: both offers, and the version the last check found.
        self.m.events.clear()
        self.m.send({"tp": "req:ota-settings"})
        settings = self.next_event("res:ota-settings", 10)
        self.assertIsInstance(settings.get("controllerUpdateAvailable"), bool, settings)
        self.assertIsInstance(settings.get("displayUpdateAvailable"), bool, settings)
        self.assertIsInstance(settings.get("latestVersion"), str, settings)


@fork_only
class FirstUpdateCheckTests(SimTestCase):
    """#294: the first release check runs a few seconds after the network is up (UpdateCheckSchedule.h), not 30 minutes
    later, so the web UI's Update knows the release with nothing pressed. The sim's check finds this build's version."""

    def test_the_release_is_known_soon_after_the_start_without_a_refresh(self):
        deadline = time.monotonic() + 30
        settings = {}
        while time.monotonic() < deadline:
            self.m.events.clear()
            self.m.send({"tp": "req:ota-settings"})  # no "update": reports only, asks for no check
            settings = self.next_event("res:ota-settings", 10)
            if settings.get("latestVersion"):
                return
            time.sleep(1)
        self.fail(f"no release known 30 s into the test: {settings}")


@fork_only
class UpdateStandbyTests(SimTestCase):
    """#275: Update puts the machine in Standby (WebUIPlugin::startUpdate()), and the download then blocks the module's
    main loop, which sends the mode, until the module restarts. A client sees the Standby before the download's first
    progress. The simulator's GitHubOTA stub downloads nothing and reports the phases at once (sim/web/GitHubOTA.h);
    run_suite.py starts the simulator with an update on offer."""

    def test_a_client_sees_standby_before_the_download_starts(self):
        self.brew_mode()
        self.m.events.clear()
        self.m.send({"tp": "req:ota-start", "cp": "display", "rid": uuid.uuid4().hex[:12]})
        deadline = time.monotonic() + 15
        while (remaining := deadline - time.monotonic()) > 0:
            message = self.m.receive(remaining) or {}
            self.assertNotEqual(message.get("tp"), "evt:ota-refused", message)
            if message.get("tp") == "evt:ota-progress":
                self.assertEqual(self.m.raw_status.get("m"), gm.MODES["standby"],
                                 "the download's first progress came before the Standby")
                return
        self.fail("no evt:ota-progress within 15 s")


@fork_only
class UpdateRefusedTests(SimTestCase):
    """#315: an Update pressed while a process runs is refused (WebUIPlugin::startUpdate(), OtaStartGate.h), and the
    module answers with evt:ota-refused, carrying the request's id and a reason. The web UI's Settings page shows the
    refusal of its own request by that id, with a text picked by the reason word for word (updateRefusal() in
    web/src/utils/updateBlock.js, tested in web/test/update-block.test.js). The simulator runs without Node, so this
    test checks the event the page reads, and that the process runs on."""

    def test_an_update_during_a_brew_is_refused_with_the_reason_the_web_ui_shows(self):
        self.select_profile(self.default_profile()["id"])
        self.heat_for_brew()
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        self.wait(["process.active==true"], 10, "the brew starts")
        rid = uuid.uuid4().hex[:12]
        self.m.events.clear()
        self.m.send({"tp": "req:ota-start", "cp": "display", "rid": rid})
        event = self.next_event("evt:ota-refused", 10, match=lambda e: e.get("rid") == rid)
        self.assertEqual(event.get("reason"), "a shot, steam, hot water or grind is running", event)
        self.assertEqual(event.get("cp"), "display", event)
        status = self.m.status()
        self.assertTrue(gm._process_active(status), f"the brew runs on: {status}")
        self.assertEqual(status["mode"], "brew")
        self.assertFalse([e for e in self.m.events if e.get("tp") == "evt:ota-progress"])


@fork_only
class SwitchResyncTests(SimTestCase):
    """GM_SWITCH_RESYNC (T-69, T-96): a latching rocker that is on when the controller link comes up is its state, not a
    press. The mock controller's hooks (sim/main.cpp) set a rocker and restart the controller; with `settle` its first read
    has every rocker off and a rocker that is on reads on a moment later. That is what the machine's controller reported
    on 2026-12-09: the report of on came 2.3 s after the link-up and started a shot.

    The restart takes the machine to Standby, so an on that acted would show as Brew or Steam mode."""

    BREW, STEAM = 0, 1
    DOWN_MS = 300
    SETTLE_MS = 1300
    # After the restart request: the link is back after DOWN_MS, the mock reports 1.2 s later, the rocker SETTLE_MS after
    # that. SwitchResync::WINDOW_MS (5 s) counts from the link-up.
    AFTER_REPORTS_S = 3.8
    AFTER_WINDOW_S = 6.5

    def tearDown(self):
        try:
            for index in (self.BREW, self.STEAM):
                self.rocker(index, False)
            self.m.pump(0.5)
        finally:
            super().tearDown()

    def rocker(self, index, on):
        status, _headers, body = self.m.http("POST", f"/sim/switch?index={index}&on={int(on)}")
        self.assertEqual(status, 200, body)

    def restart_with_late_rocker(self):
        status, _headers, body = self.m.http(
            "POST", f"/sim/controller/restart?down={self.DOWN_MS}&settle={self.SETTLE_MS}")
        self.assertEqual(status, 200, body)

    def rocker_on_through_a_late_restart(self, index):
        """The rocker is on and the machine in Standby; the controller restarts and reads it off first, on later."""
        self.rocker(index, True)
        self.m.pump(0.5)  # a press if the simulator is past its own first window, which the next line undoes
        gm.set_mode(self.m, "standby")
        self.restart_with_late_rocker()
        self.m.pump(self.AFTER_REPORTS_S)

    def test_a_brew_rocker_read_off_first_and_on_inside_the_window_is_no_press(self):
        self.rocker_on_through_a_late_restart(self.BREW)
        status = self.m.status()
        self.assertEqual(status["mode"], "standby", status)
        self.assertFalse(gm._process_active(status), status)
        self.m.pump(self.AFTER_WINDOW_S - self.AFTER_REPORTS_S)
        self.assertEqual(self.m.status()["mode"], "standby")
        # Off and on again, after the window, is the owner's press.
        self.rocker(self.BREW, False)
        self.m.pump(0.5)
        self.assertEqual(self.m.status()["mode"], "standby")
        self.rocker(self.BREW, True)
        self.wait(["mode==brew"], 10, "the rocker turned on again, after the window, is a press")

    def test_a_steam_rocker_read_off_first_and_on_inside_the_window_is_no_press(self):
        self.rocker_on_through_a_late_restart(self.STEAM)
        status = self.m.status()
        self.assertEqual(status["mode"], "standby", status)
        self.assertIn("switch", status.get("warnings") or [], status)  # the steam switch is on: shown, not acted on
        self.m.pump(self.AFTER_WINDOW_S - self.AFTER_REPORTS_S)
        self.assertEqual(self.m.status()["mode"], "standby")
        self.rocker(self.STEAM, False)
        # The warning leaves with the module's next status, which it sends every 0.5 s: wait for that, not for a fixed time.
        deadline = time.monotonic() + 5
        while "switch" in (self.m.status().get("warnings") or []):
            self.assertLess(time.monotonic(), deadline, "the warning stayed after the steam switch went off")
            self.m.pump(0.1)
        self.rocker(self.STEAM, True)
        self.wait(["mode==steam"], 10, "the rocker turned on again, after the window, is a press")


@fork_only
class ControllerLogTests(SimTestCase):
    """GM_REMOTE_LOG and GM_CONTROLLER_SLOTS: the fork's two display plugins (fork/display/), against the stand-in for the
    BlackPill on the simulated J1 (sim/comms/SimJ1.h)."""

    def log(self, since=None):
        path = "/api/controller/log" + ("" if since is None else f"?since={since}")
        status, headers, body = self.m.http("GET", path)
        self.assertEqual(status, 200, body[:200])
        return headers, body.decode("utf-8", errors="replace")

    def wait_for_line(self, line, timeout=30):
        deadline = time.monotonic() + timeout
        while True:
            _headers, text = self.log(0)
            if line in text:
                return text
            self.assertLess(time.monotonic(), deadline, f"no {line!r} in the controller log:\n{text}")
            self.m.pump(0.5)

    def test_the_log_is_served_and_read_on_from_a_position(self):
        self.wait_for_line("[sim] controller starts, slot A")
        headers, text = self.log()
        self.assertEqual(headers.get("X-Log-Link"), "up")
        start, following = int(headers["X-Log-Start"]), int(headers["X-Log-Next"])
        self.assertEqual(following - start, len(text.encode()))
        self.assertTrue(text.startswith("["), text[:80])  # from a whole line on
        headers, _text = self.log(following)
        self.assertEqual(int(headers["X-Log-Start"]), following)

    def test_a_position_that_is_not_a_number_is_refused(self):
        for since in ("x", "-1", "12x"):
            with self.subTest(since=since):
                status, _headers, body = self.m.http("GET", f"/api/controller/log?since={since}")
                self.assertEqual(status, 400, body[:200])

    def test_a_console_command_reaches_the_controller(self):
        self.wait_for_line("[module] link up")
        status, _headers, body = self.m.http("POST", "/api/controller/console", form={"cmd": "S"})
        self.assertEqual(status, 202, body)
        self.wait_for_line("[sim] console: S")
        status, _headers, body = self.m.http("POST", "/api/controller/console", form={"x": "1"})
        self.assertEqual(status, 400, body)

    def test_the_update_at_start_sends_the_build_and_sees_it_confirmed(self):
        text = self.wait_for_line("controller update: slot B runs sim-new, confirmed")
        self.assertIn("controller update: sending the slot B build", text)
        self.assertIn("controller update: the controller verified the image", text)


@fork_only
class ControllerErrorMessageTests(SimTestCase):
    """GM_CONTROLLER_SLOTS (T-89): the fork's own controller errors have a message of their own in the status that the
    web UI and the app show, not "Unknown error". The mock controller's hook (sim/main.cpp) reports an error; code 0 is
    the controller's report that clears it."""

    def tearDown(self):
        try:
            self.report_error(0)
            self.wait(["state==ready"], 10, "the controller's report of no error clears it")
        finally:
            super().tearDown()

    def report_error(self, code):
        status, _headers, body = self.m.http("POST", f"/sim/controller/error?code={code}")
        self.assertEqual(status, 200, body)

    def message_for(self, code):
        self.report_error(code)
        status = self.wait(["state==error"], 10, f"error {code} shows as the system state")
        self.assertEqual(status["mode"], "standby", status)
        return status["state_message"]

    def test_a_lost_zero_cross_is_named(self):
        self.assertEqual(self.message_for(64), "Pump zero-cross lost, restart...")  # ERROR_CODE_ZERO_CROSS

    def test_a_pressure_sensor_error_is_named(self):
        self.assertEqual(self.message_for(66), "Pressure sensor error")  # ERROR_CODE_PRESSURE_SENSOR

    def test_a_boiler_that_does_not_heat_is_named(self):
        self.assertEqual(self.message_for(65), "Boiler not heating, check thermocouple")  # ERROR_CODE_HEATER_RISE

    def test_a_code_the_module_does_not_know_stays_unknown(self):
        self.assertEqual(self.message_for(67), "Unknown error")


@fork_only
class AutotuneStepResponseTests(SimTestCase):
    """#352: the module keeps the boiler's step response from the autotune result and sends it to the controller with the
    heater settings, which sets the heater-rise check's window from it. The mock controller (sim/main.cpp) reports a result
    and shows what the module last sent."""

    def setUp(self):
        super().setUp()
        self.pid_before = self.get_json("/api/settings")["pid"]

    def tearDown(self):
        try:
            self.m.http("POST", "/api/settings", form={"pid": self.pid_before})
        finally:
            super().tearDown()

    def step_after_autotune(self, with_step, expected=None):
        status, _headers, body = self.m.http("POST", f"/sim/controller/autotune?step={1 if with_step else 0}")
        self.assertEqual(status, 200, body)
        if expected is None:
            expected = "9.000,4.600,1.4800" if with_step else "0.000,0.000,0.0000"
        deadline = time.monotonic() + 10
        while True:
            status, _headers, body = self.m.http("GET", "/sim/controller/heater")
            self.assertEqual(status, 200, body)
            text = body.decode() if isinstance(body, bytes) else body
            if text.strip() == expected:
                return
            self.assertLess(time.monotonic(), deadline, f"the module sent {text.strip()!r}, not {expected!r}")
            self.m.pump(0.5)

    def test_the_step_response_reaches_the_controller(self):
        self.step_after_autotune(True)

    def test_a_result_without_one_clears_the_old_one(self):
        # The gains change with each autotune, so a step response from an earlier one no longer belongs to them.
        self.step_after_autotune(True)
        self.step_after_autotune(False)


@fork_only
class AutotuneRestTests(SimTestCase):
    """GM_AUTOTUNE_REST (#429): an autotune asked for on a boiler that was just heated waits in Standby, showing as
    autotuning, until heater and pump have been off for a minute (fork/display/AutotuneRest.h). A mode change calls it off
    until then, and is refused once it runs. The mock controller answers an autotune with a result 1.5 s after it gets
    it."""

    def setUp(self):
        super().setUp()
        self.pid_before = self.get_json("/api/settings")["pid"]

    def tearDown(self):
        # A test that failed half-way must not leave the simulator autotuning for the tests after it: a waiting autotune
        # ends with the mode change, a running one with its result.
        try:
            self.change_mode("standby")
            self.wait(["state==ready"], 10, "no autotune is left behind")
            self.m.http("POST", "/api/settings", form={"pid": self.pid_before})
        finally:
            super().tearDown()

    def change_mode(self, name):
        self.m.send({"tp": "req:change-mode", "mode": gm.MODES[name]})

    def shown_as_waiting(self):
        return self.m.raw_status["sys"]["aw"]  # the web UI shows its Cancel button by this

    def ask_while_heating(self):
        self.brew_mode()
        self.m.pump(3)
        self.m.events.clear()
        self.m.send({"tp": "req:autotune-start", "time": 60, "samples": 6, "wattage": 1360})
        self.wait(["state==autotuning", "mode==standby"], 10, "the autotune shows from the moment it is asked for")
        self.assertTrue(self.shown_as_waiting())

    def assert_not_sent_for(self, seconds):
        self.m.pump(seconds)
        self.assertEqual([e for e in self.m.events if str(e.get("tp")).startswith("evt:autotune")], [])
        self.assertEqual(self.m.status()["state"], "autotuning")

    def test_a_mode_change_ends_a_waiting_autotune(self):
        self.ask_while_heating()
        self.assert_not_sent_for(5)
        self.change_mode("brew")
        self.next_event("evt:autotune-failed", 10)
        self.wait(["state==ready", "mode==brew"], 10, "the machine is ready again, in the mode that was asked for")
        self.assertFalse(self.shown_as_waiting())

    def test_standby_asked_for_again_ends_a_waiting_autotune(self):
        # What the web UI's Cancel button sends.
        self.ask_while_heating()
        self.change_mode("standby")
        self.next_event("evt:autotune-failed", 10)
        self.wait(["state==ready", "mode==standby"], 10, "the machine is ready again")
        self.assertFalse(self.shown_as_waiting())

    def test_it_runs_after_a_minute_of_rest_and_then_no_mode_change_ends_it(self):
        self.ask_while_heating()
        self.assert_not_sent_for(45)
        deadline = time.monotonic() + 30
        while self.shown_as_waiting():
            self.assertLess(time.monotonic(), deadline, "the autotune did not start")
            self.m.receive(0.2)
        self.change_mode("brew")
        self.next_event("evt:autotune-result", 10)
        status = self.wait(["state==ready"], 10, "the machine is ready after the result")
        self.assertEqual(status["mode"], "standby")
        self.assertEqual([e for e in self.m.events if e.get("tp") == "evt:autotune-failed"], [])


@fork_only
class ProfileStepResponseTests(SimTestCase):
    """#358: before an autotune has measured the boiler, the selected machine profile's step response
    (fork/display/ProfileBoilerStep.h) goes to the controller, which sets the heater-rise window from it (35 s for the
    Gaggia Classic); a profile without one sends none, and the controller waits 45 s."""

    def setUp(self):
        super().setUp()
        settings = self.get_json("/api/settings")
        self.pid_before = settings["pid"]
        self.selection_before = settings.get("machineProfileSelection", "")

    def tearDown(self):
        try:
            self.m.http("POST", "/api/settings",
                        form={"pid": self.pid_before, "machineProfileSelection": self.selection_before})
        finally:
            super().tearDown()

    def select(self, profile_id):
        path = os.path.join(os.path.dirname(__file__), "..", "..", "..", "web", "src", "data", "machineProfiles",
                            f"{profile_id}.json")
        with open(path, encoding="utf-8") as f:
            profile = json.load(f)
        status, _headers, body = self.m.http("POST", "/api/settings",
                                             form={"machineProfileSelection": json.dumps(profile)})
        self.assertEqual(status, 200, body)

    def test_a_classic_without_an_autotune_gets_its_profile_step(self):
        self.select("gaggia-classic")
        AutotuneStepResponseTests.step_after_autotune(self, False, "14.000,8.500,1.0000")

    def test_an_autotune_step_wins_over_the_profile(self):
        self.select("gaggia-classic")
        AutotuneStepResponseTests.step_after_autotune(self, True)

    def test_a_silvia_sends_none(self):
        self.select("rancilio-silvia")
        AutotuneStepResponseTests.step_after_autotune(self, False)


def masked_text_frame(payload):
    """A WebSocket text frame as a client sends it: RFC 6455 has a client mask its frames."""
    assert len(payload) < 126, "a longer payload needs the extended length"
    key = os.urandom(4)
    return bytes([0x81, 0x80 | len(payload)]) + key + bytes(b ^ key[i % 4] for i, b in enumerate(payload))


@fork_only
class ClientResetTests(SimTestCase):
    """#295: a client that resets its connection while the simulator writes to it ends that connection, not the simulator.
    The simulator's web server (sim/web/ESPAsyncWebServer.cpp) ignores SIGPIPE. Upstream's does not: after a reset, its
    first write to the socket fails and the second raises SIGPIPE, which ends the program with exit status -13."""

    UPGRADE = (b"GET /ws HTTP/1.1\r\nHost: sim\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               b"Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n")

    def test_a_client_that_resets_while_the_simulator_writes_to_it_leaves_it_running(self):
        host, port = HOST.rsplit(":", 1)
        sock = socket.socket()
        # A small receive window, which the replies below fill: the simulator then waits in its send loop for the reset.
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
        sock.settimeout(5)
        sock.connect((host, int(port)))
        try:
            sock.sendall(self.UPGRADE)
            reply = b""
            while b"\r\n\r\n" not in reply:
                reply += sock.recv(1)
            self.assertIn(b" 101 ", reply.split(b"\r\n")[0])
            request = json.dumps({"tp": "req:profiles:list", "rid": "client-reset"}).encode()
            sock.sendall(masked_text_frame(request) * 200)
            time.sleep(1)
        finally:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            sock.close()  # a reset, with replies still to send
        time.sleep(1)
        self.assertEqual(self.m.http("GET", "/api/status")[0], 200)


@fork_only
class KitchenScaleCalibrationTests(SimTestCase):
    """#299: the web UI's kitchen-scale pump calibration (web/src/utils/manualPumpCalibration.js, its math tested in
    web/test/manual-pump-calibration.test.js) relies on the module for three things: a utility profile is not saved as
    a shot, a phase ends on a pressure target so the hold is timed from there, and the shot log names the hold phase.
    The profiles below mirror setupProfile() and runProfile() there."""

    @staticmethod
    def pressure_phase(name, phase, duration, pressure, transition, targets=None):
        return {"name": name, "phase": phase, "valve": 0, "duration": duration, "temperature": 0,
                "transition": {"type": transition, "duration": 5 if transition == "ease-out" else 0, "adaptive": True},
                "pump": {"target": "pressure", "pressure": pressure, "flow": 0}, "targets": targets or []}

    def run_profile(self, profile):
        """Save and select the profile, start it in brew mode, and return the ids of the shots saved before it. The
        caller removes the profile with remove_profile()."""
        reply = self.m.request("req:profiles:save", {"profile": profile}, timeout=10)
        self.assertFalse(reply.get("error"), reply)
        self.select_profile(profile["id"])
        gm.set_mode(self.m, "brew")
        before = set(self.newest_shot_ids())
        self.m.events.clear()
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        self.wait(["process.active==true"], 10, "the run starts")
        return before

    def remove_profile(self, profile_id):
        status = self.m.status()
        if gm._process_active(status):
            self.m.send({"tp": "req:process:deactivate"})
            self.wait(["process.active==false"], 10, "the run stops")
        self.select_profile(self.default_profile()["id"])
        self.m.request("req:profiles:delete", {"id": profile_id}, timeout=10)

    def test_the_set_up_run_is_not_saved_as_a_shot(self):
        profile = {"id": "pump-flow-calibration-setup", "label": "[Calibration] Set 1 bar", "type": "pro",
                   "temperature": 30, "utility": True,
                   "phases": [self.pressure_phase("Set 1 bar", "preinfusion", 60, 1, "ease-out")]}
        try:
            before = self.run_profile(profile)
            self.wait(["pressure>0.7"], 15, "the pump builds the pressure")
            self.m.send({"tp": "req:process:deactivate"})
            self.wait(["process.active==false"], 10, "the set-up run stops when asked")
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                self.m.receive(0.5)
            self.assertFalse([e for e in self.m.events if e.get("tp") == "evt:history-shot-saved"])
            self.assertEqual(set(self.newest_shot_ids()), before)
        finally:
            self.remove_profile(profile["id"])

    def test_a_run_holds_the_pressure_for_its_time_after_reaching_it(self):
        profile = {"id": "pump-flow-calibration-run", "label": "[Calibration] 9 bar, 10 s", "type": "pro",
                   "temperature": 30,
                   "phases": [
                       self.pressure_phase("Build 9 bar", "preinfusion", 20, 9, "ease-out",
                                           [{"type": "pressure", "operator": "gte", "value": 8.55}]),
                       self.pressure_phase("Measure 9 bar", "brew", 10, 9, "instant"),
                   ]}
        try:
            before = self.run_profile(profile)
            self.wait(["process.active==false"], 60, "the run ends by itself")
            saved = self.next_event("evt:history-shot-saved", 30)
        finally:
            self.remove_profile(profile["id"])
        shot_id = int(saved["id"])
        self.assertNotIn(shot_id, before)

        header, samples = gm.fetch_shot(self.m, shot_id)
        names = [p["name"] for p in header["phases"]]
        self.assertIn("Measure 9 bar", names, header["phases"])
        hold_transition = header["phases"][names.index("Measure 9 bar")]
        self.assertEqual(hold_transition["exit_reason"], "pressure target", header["phases"])
        # Samples recorded while a weight settles after the pump stopped carry the hold's name; the web UI skips them.
        hold = [s for s in samples if s.get("phase") == "Measure 9 bar" and not (s.get("system_info", 0) & 0x10)]
        self.assertGreater(len(hold), 2)
        hold_s = (hold[-1]["time_ms"] - hold[0]["time_ms"]) / 1000
        self.assertTrue(9 <= hold_s <= 12, f"hold {hold_s} s")
        mean = sum(s["pressure"] for s in hold) / len(hold)
        self.assertLess(abs(mean - 9), 0.9, f"mean hold pressure {mean}")
        pumped = sum(b["pump_flow"] * (b["time_ms"] - a["time_ms"]) / 1000 for a, b in zip(samples, samples[1:]))
        self.assertGreater(pumped, 0)

    def test_the_boiler_cooling_run_holds_1_bar_with_the_heater_target_low_and_is_not_saved(self):
        """#304: the web UI's Cool the boiler card (web/src/utils/boilerCooling.js) runs this profile and stops it when
        the boiler reads the target. Brew mode must take the profile's 20 C as the heater's target, so the heater stays
        off while hot water leaves, and the run must not be saved as a shot."""
        profile = {"id": "boiler-cooling", "label": "[Utility] Cool the boiler", "type": "pro", "temperature": 20,
                   "utility": True, "phases": [self.pressure_phase("Cool", "brew", 180, 1, "ease-out")]}
        try:
            before = self.run_profile(profile)
            self.wait(["target_temp==20"], 10, "the heater's target is the profile's 20 C")
            self.wait(["pressure>0.7"], 15, "the pump builds about 1 bar")
            self.m.send({"tp": "req:process:deactivate"})
            self.wait(["process.active==false"], 10, "the cooling run stops when asked")
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                self.m.receive(0.5)
            self.assertFalse([e for e in self.m.events if e.get("tp") == "evt:history-shot-saved"])
            self.assertEqual(set(self.newest_shot_ids()), before)
        finally:
            self.remove_profile(profile["id"])

    def test_a_tube_fill_run_pumps_through_the_group_with_the_heater_target_low_and_is_not_saved(self):
        """#497: the web UI's Tube fill card (web/src/utils/tubeFill.js) runs this profile, with six phases of 15 s in
        place of these two of 4 s."""
        phases = [{"name": f"Tube fill {i + 1}", "phase": "brew", "valve": 1, "duration": 4, "temperature": 0,
                   "transition": {"type": "instant", "duration": 0, "adaptive": True},
                   "pump": {"target": "flow", "pressure": 0, "flow": flow}} for i, flow in enumerate((2, 1))]
        profile = {"id": "tube-fill", "label": "[Utility] Tube fill", "type": "pro", "temperature": 1, "utility": True,
                   "phases": phases}
        # A boiler above 98 C would hold the start.
        self.m.send({"tp": "req:change-mode", "mode": 0})
        self.wait(["temp<=98"], 240, "the boiler is at or below 98 C")
        try:
            before = self.run_profile(profile)
            self.wait(["target_temp==1"], 3, "the heater's target is the profile's 1 C")
            self.wait(["flow>1.5"], 4, "the pump gives about 2 ml/s")
            self.wait(["process.active==true", "process.phase==Tube fill 2", "flow>0.5", "flow<1.5"], 6, "then about 1 ml/s")
            self.wait(["process.active==false"], 10, "the run ends by itself")
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                self.m.receive(0.5)
            self.assertFalse([e for e in self.m.events if e.get("tp") == "evt:history-shot-saved"])
            self.assertEqual(set(self.newest_shot_ids()), before)
        finally:
            self.remove_profile(profile["id"])


@fork_only
class ScaledTempOffsetTests(SimTestCase):
    """GM_SCALED_TEMP_OFFSET: the Temperature Offset fades with temperature (fork/display/ScaledTempOffset.h). The heater's
    setpoint and the shown temperature must be inverses, or the shown temperature settles off the target."""

    def test_with_an_offset_the_shown_temperature_settles_on_the_target(self):
        before = self.get_json("/api/settings")["temperatureOffset"]
        status, _h, body = self.m.http("POST", "/api/settings", form={"temperatureOffset": 10})
        self.assertEqual(status, 200, body[:200])
        try:
            target = self.heat_for_brew()
            self.wait([f"temp>={target - 0.5}", f"temp<={target + 0.5}"], HEAT_TIMEOUT_S,
                      "the shown temperature settles on the brew target")
        finally:
            self.m.http("POST", "/api/settings", form={"temperatureOffset": before})


@fork_only
class GroupWarmupTests(SimTestCase):
    """#380: with Boost Warm-up on, a start from standby with a cold boiler heats past the brew target, and switching it
    off hands the boiler back to the target (fork/display/GroupWarmup.h). The mock controller reports no heater duty, so
    here the boost runs until something ends it."""

    def set_warmup(self, on):
        status, _h, body = self.m.http("POST", "/api/settings", form={"groupWarmup": "true" if on else "false"})
        self.assertEqual(status, 200, body[:200])
        self.assertEqual(self.get_json("/api/settings")["groupWarmup"], on)

    def test_a_cold_start_boosts_and_switching_it_off_hands_back(self):
        self.assertFalse(self.get_json("/api/settings")["groupWarmup"], "off by default")
        target = self.brew_mode()
        gm.set_mode(self.m, "standby")
        self.wait(["target_temp==0"], 10, "standby turns the heater's target off")
        # The boost rises with how far below the target the start is: from 40 C below, several degrees above it.
        self.wait([f"temp<{target - 40}"], 240, "the boiler cools in standby")
        self.set_warmup(True)
        try:
            self.brew_mode()
            self.wait([f"temp>{target + 5}"], 60, "the boost heats past the brew target")
            self.set_warmup(False)
            self.wait([f"temp<={target + 1}"], 60, "switched off, the boiler goes back to the target")
        finally:
            self.set_warmup(False)
            gm.set_mode(self.m, "standby")


@fork_only
class BrewGuardTests(SimTestCase):
    """#470: above 98 C no shot starts, off the target a start asks first, and cooling through the steam wand ends at the
    target (fork/display/BrewGuard.h). Steam heats the mock boiler; back in Brew it falls to the target in half a minute."""

    def tearDown(self):
        self.m.http("POST", "/sim/switch?index=0&on=0")
        super().tearDown()

    def switch(self, on):
        status, _h, body = self.m.http("POST", f"/sim/switch?index=0&on={int(on)}")
        self.assertEqual(status, 200, body[:200])

    def status_after(self, seconds):
        """The status once `seconds` of frames have been read: status() alone answers from the last one received."""
        deadline = time.monotonic() + seconds
        while (left := deadline - time.monotonic()) > 0:
            self.m.receive(min(left, 0.5))
        return self.m.status()

    def hot_boiler(self):
        """Brew mode with the boiler at steam temperature and nothing running."""
        target = self.brew_mode()
        gm.set_mode(self.m, "steam")
        self.wait(["temp>140"], 120, "steam heats the boiler")
        gm.set_mode(self.m, "brew")
        self.wait(["temp>105", "other.bg.h==2", "other.bg.c==1"], 5, "back in brew the boiler is too hot and nothing runs")
        return target

    def test_a_hot_boiler_holds_shots_until_it_is_at_98(self):
        self.hot_boiler()
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        self.switch(True)
        status = self.status_after(1.5)
        self.assertFalse(gm._process_active(status), "a shot started on a hot boiler")
        self.assertGreater(status["temp"], 98)
        self.switch(False)
        self.assertLessEqual(self.wait(["other.bg.h==0"], 90, "the boiler falls")["temp"], 98.5)

    def test_off_the_target_the_second_press_of_the_switch_brews(self):
        self.hot_boiler()
        self.wait(["other.bg.h==0", "other.bg.o==true"], 60, "below the limit, still off the target")
        # A target far from the boiler keeps it off the target for the rest of the test.
        cold = dict(self.default_profile(), id="", label="Off target", temperature=60)
        saved = self.m.request("req:profiles:save", {"profile": cold}, timeout=10)["profile"]
        try:
            self.select_profile(saved["id"])
            self.wait(["other.bg.o==true"], 10, "the new target is far off")
            self.m.events.clear()
            self.switch(True)
            event = self.next_event("evt:brew:confirm", 5)
            self.assertIn("temperature", [w["k"] for w in event["warn"]])
            self.assertFalse(gm._process_active(self.status_after(1.5)), "the first press only asks")
            self.switch(False)
            time.sleep(0.5)
            self.switch(True)
            self.wait(["process.active==true"], 5, "the second press brews")
            self.switch(False)
            self.assertFalse(gm._process_active(self.status_after(1.5)), "the switch off ends the shot")
            self.m.events.clear()
            self.switch(True)
            self.next_event("evt:brew:confirm", 5)
            self.switch(False)
            self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
            self.wait(["process.active==true"], 5, "the answer on the page brews")
            self.m.send({"tp": "req:process:deactivate"})
            self.assertFalse(gm._process_active(self.status_after(1.5)), "stopped on the page")
            self.m.events.clear()
            self.switch(True)
            self.next_event("evt:brew:confirm", 5)
            self.assertFalse(gm._process_active(self.status_after(1.5)), "a question answered on the page is closed")
        finally:
            self.switch(False)
            self.assertFalse(gm._process_active(self.status_after(1.5)), "the switch off ends the shot")
            self.select_profile(self.default_profile()["id"])
            self.m.request("req:profiles:delete", {"id": saved["id"]}, timeout=10)

    def test_cooling_runs_only_when_asked_and_ends_at_the_target(self):
        target = self.hot_boiler()
        self.m.send({"tp": "req:cool:start"})
        status = self.wait(["other.bg.c==2", "process.active==true"], 5, "cooling runs")
        self.assertIn("Cool", str(status["process"]))
        self.wait(["target_temp<50"], 5, "the heater is off")
        self.wait([f"temp<{target + 6}", "target_flow>0", "target_flow<=3.5"], 60, "less water near the target")
        status = self.wait(["other.bg.c==0", "other.bg.cr==1"], 60, "cooling ends by itself")
        self.assertLessEqual(status["temp"], target + 1)
        self.wait([f"target_temp=={target}"], 10, "the boiler holds the brew temperature again")
        self.m.send({"tp": "req:cool:start"})
        self.assertFalse(gm._process_active(self.status_after(1.5)), "a boiler at the target is not cooled")

    def set_warmup(self, on):
        status, _h, body = self.m.http("POST", "/api/settings", form={"groupWarmup": "true" if on else "false"})
        self.assertEqual(status, 200, body[:200])

    def test_a_boost_cut_short_by_steam_leaves_cooling_possible(self):
        """The boost's hold stands until the boiler is back at the target; it must not stop the cooling that gets it there."""
        target = self.brew_mode()
        gm.set_mode(self.m, "standby")
        self.wait([f"temp<{target - 40}"], 240, "the boiler cools in standby")
        self.set_warmup(True)
        try:
            self.brew_mode()
            self.wait([f"temp>{target + 5}", "other.gwh==true", "other.bg.h==1", "other.bg.c==0"], 60, "the boost holds shots")
            gm.set_mode(self.m, "steam")
            self.wait(["temp>140"], 120, "steam heats the boiler")
            gm.set_mode(self.m, "brew")
            self.wait(["temp>105", "other.gwh==true", "other.bg.h==2", "other.bg.c==1"], 5, "held twice, cooling is offered")
            self.m.send({"tp": "req:cool:start"})
            self.wait(["other.bg.c==2", "process.active==true"], 5, "cooling runs")
            self.wait(["other.bg.cr==1"], 60, "cooling ends at the target")
            self.wait(["other.gwh==false", "other.bg.h==0"], 30, "both holds are gone")
        finally:
            self.set_warmup(False)

    def test_cooling_stops_by_hand_and_with_the_mode(self):
        self.hot_boiler()
        self.m.send({"tp": "req:cool:start"})
        self.wait(["other.bg.c==2"], 5, "cooling runs")
        self.m.send({"tp": "req:process:deactivate"})
        self.wait(["other.bg.c!=2", "other.bg.cr==5"], 5, "stopped by hand")
        self.hot_boiler()
        self.m.send({"tp": "req:cool:start"})
        self.wait(["other.bg.c==2"], 5, "cooling runs again")
        # The steam rocker changes the mode without ending the process.
        self.m.http("POST", "/sim/switch?index=1&on=1")
        try:
            self.wait(["other.bg.c==0", "other.bg.cr==5"], 5, "steam mode ends the cooling")
        finally:
            self.m.http("POST", "/sim/switch?index=1&on=0")


WIDE = os.environ.get("GM_SIM_ENV") == "display-sim-wide"


@fork_only
@unittest.skipUnless(WIDE, "the wide display's layout (GM_SIM_ENV=display-sim-wide)")
class WideLayoutTests(SimTestCase):
    """#372: the wide display's screens answer taps where fork/ui-wide/README.md places their buttons."""

    def post(self, path):
        status, _headers, body = self.m.http("POST", path, form={})
        self.assertEqual(status, 200, body[:200])
        return body

    def tap(self, x, y):
        self.post(f"/sim/tap?x={x}&y={y}")
        time.sleep(1.0)

    def test_the_screen_is_536_by_240(self):
        bmp = self.post("/sim/screenshot")
        self.assertEqual(bmp[:2], b"BM")
        self.assertEqual(struct.unpack("<ii", bmp[18:26]), (536, 240))

    def crop(self, x, y, w, h):
        """The pixels of a part of the screen."""
        bmp = self.post("/sim/screenshot")
        start, width, height, bits = struct.unpack_from("<I", bmp, 10) + struct.unpack_from("<ii", bmp, 18) + (bmp[28],)
        size = bits // 8
        stride = (width * size + 3) // 4 * 4
        rows = range(y, y + h) if height < 0 else range(height - y - h, height - y)
        return b"".join(bmp[start + r * stride + x * size : start + r * stride + (x + w) * size] for r in rows)

    def test_a_swipe_up_opens_the_menu(self):
        self.tap(506, 200)  # past the welcome screen
        gm.set_mode(self.m, "water")
        time.sleep(1)
        self.post("/sim/tap?x=268&y=170&tox=268&toy=60")
        time.sleep(1)
        self.wait(["mode==brew"], 5, "the menu leaves water, as the menu button does")
        self.tap(322, 95)  # water, third of the menu's four
        self.wait(["mode==water"], 5, "water from the menu a swipe opened")

    def test_the_water_button_shows_pause_while_water_runs(self):
        button = (410, 92, 40, 40)
        self.tap(506, 200)  # past the welcome screen
        gm.set_mode(self.m, "water")
        time.sleep(1)
        play = self.crop(*button)
        self.tap(430, 112)
        self.wait(["process.active==true"], 10, "the button starts the water")
        time.sleep(1)
        self.assertNotEqual(self.crop(*button), play, "the button still shows play while water runs")
        self.tap(430, 112)
        self.wait(["process.active==false"], 10, "the button stops the water")
        time.sleep(1)
        self.assertEqual(self.crop(*button), play, "the button does not show play again")

    def test_menu_then_water_then_the_action_button(self):
        self.tap(506, 200)  # past the welcome screen of a first start; on any other screen nothing is there
        gm.set_mode(self.m, "brew")
        time.sleep(1.0)
        self.tap(268, 212)  # the menu icon, bottom centre; the screen's middle container must not cover it
        self.tap(322, 95)  # water, third of the menu's four
        self.wait(["mode==water"], 5, "water from the menu")
        self.tap(430, 112)  # the action button, the same spot on every screen
        self.wait(["process.active==true"], 5, "the water button")


@fork_only
@unittest.skipUnless(WIDE, "the drinks, built with the wide display (GM_SIM_ENV=display-sim-wide)")
class DrinksTests(SimTestCase):
    """#382: the drinks the wide display offers, kept on the module and edited over the WebSocket."""

    def drinks(self):
        reply = self.m.request("req:drinks:list", timeout=10)
        self.assertNotIn("error", reply)
        return reply

    def test_a_first_start_seeds_at_least_one_drink(self):
        reply = self.drinks()
        self.assertGreaterEqual(len(reply["drinks"]), 1)
        self.assertEqual(reply["selected"], reply["drinks"][0]["id"])  # the default is the first

    def test_save_select_and_refuse(self):
        before = self.drinks()["drinks"]
        profile = before[0]["profile"]
        mine = [
            {"id": "t-esp", "name": "Espresso", "icon": "auto", "profile": profile, "weight": 36, "after": "none",
             "steamTimeout": 5},
            {"id": "t-cap", "name": "Cappuccino", "icon": "auto", "profile": profile, "weight": 40, "after": "steam",
             "steamTimeout": 4},
        ]
        try:
            reply = self.m.request("req:drinks:save", {"drinks": mine}, timeout=10)
            self.assertNotIn("error", reply)
            self.assertEqual([d["id"] for d in reply["drinks"]], ["t-esp", "t-cap"])
            self.assertEqual(reply["drinks"][1]["after"], "steam")

            reply = self.m.request("req:drinks:select", {"id": "t-cap"}, timeout=10)
            self.assertNotIn("error", reply)
            self.assertEqual(reply["selected"], "t-cap")
            self.assertEqual(self.m.request("req:drinks:select", {"id": "nope"}, timeout=10).get("error"),
                             "Drink not found")

            bad = [dict(mine[0], weight=900)]
            self.assertEqual(self.m.request("req:drinks:save", {"drinks": bad}, timeout=10).get("error"),
                             "Drink weight out of range")
            unknown = [dict(mine[0], profile="no-such-profile")]
            self.assertIn("profile", self.m.request("req:drinks:save", {"drinks": unknown}, timeout=10).get("error"))
            self.assertEqual([d["id"] for d in self.drinks()["drinks"]], ["t-esp", "t-cap"])  # refused saves change nothing
        finally:
            self.m.request("req:drinks:save", {"drinks": before}, timeout=10)


# The settings page's own save code (web/src/pages/Settings/settingsForm.js): what the stale page below sends.
SETTINGS_FORM_JS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "web", "src", "pages",
                                "Settings", "settingsForm.js")
SAVE_BODY_JS = """
const { buildSubmitFormData, changedFields } = await import(process.argv[1]);
const { form, loaded } = JSON.parse(await new Response(process.stdin).text());
console.log(JSON.stringify(Object.fromEntries(buildSubmitFormData(changedFields(form, loaded, new Set()), false))));
"""


@fork_only
class StaleSettingsSaveTests(SimTestCase):
    """#400: a settings page saves only what changed on it, so it does not undo what another session changed since."""

    def save_body(self, form, loaded):
        url = "file://" + os.path.abspath(SETTINGS_FORM_JS)
        result = subprocess.run(["node", "--input-type=module", "-e", SAVE_BODY_JS, url], check=True,
                                capture_output=True, text=True, input=json.dumps({"form": form, "loaded": loaded}))
        return json.loads(result.stdout)

    def test_a_stale_page_keeps_what_another_session_changed(self):
        stale = self.get_json("/api/settings")  # the page as it loaded, before the other session's change
        steam, timeout = stale["targetSteamTemp"], stale["standbyTimeout"]
        other_steam = steam - 1 if steam > 130 else steam + 1
        new_timeout = timeout + 60
        try:
            status, _h, body = self.m.http("POST", "/api/settings", form={"targetSteamTemp": other_steam})
            self.assertEqual(status, 200, body[:200])

            form = self.save_body(dict(stale, standbyTimeout=new_timeout), stale)
            self.assertEqual(form, {"standbyTimeout": str(new_timeout)})
            status, _h, body = self.m.http("POST", "/api/settings", form=form)
            self.assertEqual(status, 200, body[:200])

            after = self.get_json("/api/settings")
            self.assertEqual(after["standbyTimeout"], new_timeout)
            self.assertEqual(after["targetSteamTemp"], other_steam)
        finally:
            self.m.http("POST", "/api/settings", form={"targetSteamTemp": steam, "standbyTimeout": timeout})

    def test_a_save_with_nothing_changed_keeps_every_setting(self):
        # What a browser posts for an empty FormData: the closing boundary only.
        boundary = "----WebKitFormBoundaryGmEmptySave0"
        before = self.get_json("/api/settings")
        request = urllib.request.Request(f"http://{self.m.address()}/api/settings", data=f"--{boundary}--\r\n".encode(),
                                         method="POST")
        request.add_header("Content-Type", f"multipart/form-data; boundary={boundary}")
        with urllib.request.urlopen(request, timeout=10) as response:
            self.assertEqual(response.status, 200)
            answer = json.loads(response.read())
        # The answer is the settings as stored, with the save's own status fields beside them.
        common = before.keys() & answer.keys()
        self.assertGreater(len(common), 20, sorted(answer))
        self.assertEqual({k: answer[k] for k in common}, {k: before[k] for k in common})
        self.assertEqual(self.get_json("/api/settings"), before)


if __name__ == "__main__":
    unittest.main()
