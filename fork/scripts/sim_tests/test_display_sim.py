"""Black-box tests of the display firmware, run against upstream's desktop simulator (display-sim, sim/README.md).

They talk to the simulator the way the web UI and fork/scripts/bench/gm.py talk to the module: HTTP and the /ws WebSocket.
The controller behind the simulator is upstream's mock (sim/comms/MockController.cpp), so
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
import simtime as time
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
        # From both sides: an earlier test can leave the boiler above 98 C, where the fork starts no shot (BrewGuard.h).
        self.wait([f"temp>={target - 2}", f"temp<={target + 2}"], HEAT_TIMEOUT_S, "the boiler reaches the brew temperature")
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

    @fork_only
    def test_a_shot_log_starts_with_the_shot_when_its_file_is_slow_to_open(self):
        """#648: on the display, making the file once took 7 s."""
        self.select_profile(self.default_profile()["id"])
        self.heat_for_brew()
        status, _headers, body = self.m.http("POST", "/sim/shot-file?open=3000")
        self.assertEqual(status, 200, body)
        self.m.events.clear()
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        self.wait(["process.active==true"], 10, "the brew starts")
        self.m.pump(12)
        self.m.send({"tp": "req:process:deactivate"})
        saved = self.next_event("evt:history-shot-saved", 30)

        header, samples = gm.fetch_shot(self.m, int(saved["id"]))
        self.assertFalse(header["incomplete"], header)
        times = [s["time_ms"] for s in samples]
        self.assertLess(times[0], 1000)
        self.assertLess(max(b - a for a, b in zip(times, times[1:])), 1000)
        self.assertEqual(header["phases"][0]["sample"], 0, header["phases"])
        self.assertLess(header["duration_s"], 20)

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

    @fork_only
    def test_the_list_comes_from_memory_and_follows_every_change(self):
        """#659: with the files moved away the list stays whole, also after a profile was saved, renamed and deleted."""
        folder = os.path.join(os.path.dirname(os.environ["GM_SIM_LOG"]), "sim_data", "littlefs", "p")
        away = folder + "-away"

        def listed_without_files():
            os.rename(folder, away)
            try:
                return {p["id"]: p["label"] for p in self.profiles()}
            finally:
                os.rename(away, folder)

        before = {p["id"]: p["label"] for p in self.profiles()}
        self.assertEqual(listed_without_files(), before)

        profile = {k: v for k, v in self.default_profile().items() if k not in ("id", "selected", "favorite")}
        for label in ("sim-test new", "sim-test renamed"):
            profile["label"] = label
            reply = self.m.request("req:profiles:save", {"profile": profile}, timeout=10)
            self.assertFalse(reply.get("error"), reply)
            profile["id"] = reply["profile"]["id"]
            self.assertEqual({p["id"]: p["label"] for p in self.profiles()}, {**before, profile["id"]: label})
            self.assertEqual(listed_without_files(), {**before, profile["id"]: label})
            with open(os.path.join(folder, profile["id"] + ".json"), encoding="utf-8") as f:
                self.assertEqual(json.load(f)["label"], label)

        reply = self.m.request("req:profiles:delete", {"id": profile["id"]}, timeout=10)
        self.assertFalse(reply.get("error"), reply)
        self.assertEqual({p["id"]: p["label"] for p in self.profiles()}, before)
        self.assertEqual(listed_without_files(), before)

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


@fork_only
class BoilerStepTests(SimTestCase):
    def test_the_settings_carry_the_boiler_step(self):
        before = self.get_json("/api/settings")["boilerStep"]
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"boilerStep": before}))
        step = "8.000,4.740,1.4990"
        self.m.http("POST", "/api/settings", form={"boilerStep": step})
        self.assertEqual(self.get_json("/api/settings")["boilerStep"], step)
        self.m.http("POST", "/api/settings", form={"boilerStep": "8.000,0,1.4990"})
        self.assertEqual(self.get_json("/api/settings")["boilerStep"], step, "a broken value was stored")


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

    def test_a_page_gets_the_storage_figures_soon_after_it_asks(self):
        # Read in a task: the first answer after a start goes out without them, and another follows with them.
        self.m.events.clear()
        self.m.send({"tp": "req:ota-settings"})
        settings = self.next_event("res:ota-settings", 10, match=lambda e: "spiffsTotal" in e)
        self.assertEqual((settings["spiffsTotal"], settings["spiffsUsed"], settings["spiffsUsedPct"]), (16 << 20, 1 << 20, 6))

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

    def test_the_main_loop_runs_on_during_a_check(self):
        # The main loop sends evt:status. The sim's check takes 2.5 s and ends with a status of its own.
        self.m.pump(3)  # a check that already runs ends
        self.m.events.clear()
        self.m.send({"tp": "req:ota-settings", "update": True, "channel": "latest"})
        self.next_event("res:ota-settings", 10)  # the answer to the request
        self.m.events.clear()
        started = last = time.monotonic()
        longest = 0
        while time.monotonic() - started < 10:
            message = self.m.receive(1) or {}
            now = time.monotonic()
            if message.get("tp") == "evt:status":
                longest = max(longest, now - last)
                last = now
            # The answer can be followed by one with new storage figures; the check's comes after its 2.5 s.
            if message.get("tp") == "res:ota-settings" and now - started > 2:
                self.assertLess(max(longest, now - last), 1.5, "the status stopped during the check")
                return
        self.fail("the check did not end within 10 s")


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
class DisplayLogTests(SimTestCase):
    """GM_DISPLAY_LOG: the display's own log (fork/display/DisplayLog.h). boot_wifi_never.py checks what is saved."""

    def test_the_log_is_served_and_read_on_from_a_position(self):
        status, headers, body = self.m.http("GET", "/api/display/log?since=0")
        self.assertEqual(status, 200, body[:200])
        self.assertIn(b"======== Start, version", body)
        following = headers["X-Log-Next"]
        self.m.request("req:profiles:list")
        status, headers, body = self.m.http("GET", f"/api/display/log?since={following}")
        self.assertEqual((status, headers["X-Log-Start"]), (200, following))
        self.assertIn(b"Handling request: req:profiles:list", body)

    def test_a_flush_can_be_read_second_by_second(self):
        gm.set_mode(self.m, "brew")
        self.addCleanup(gm.set_mode, self.m, "standby")
        _status, headers, _body = self.m.http("GET", "/api/display/log")
        self.m.send({"tp": "req:flush:start"})
        self.wait(["process.active==true"], 10, "the flush starts")
        self.wait(["process.active==false"], 60, "the flush ends by itself")
        time.sleep(8)  # a line holds six readings
        _status, _headers, log = self.m.http("GET", f"/api/display/log?since={headers['X-Log-Next']}")
        reading = rb" [\d.]+/\d+/[\d.]+/\d+/[\d.]+"
        for part in (
            rb"Brew starts: profile Flush, heater gains [\d.,]+, pump [\d.,]+, offset \d+ C",
            rb"Brew on, 1 s, target [\d.]+ \([\d.]+\), C/heater/bar/pump/ml/s:(" + reading + rb")+\n",
            rb"Brew ends: [\d.]+ ml pumped",
            rb"Brew, 1 s, target",
        ):
            self.assertRegex(log, part)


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


class ClientResetTests(SimTestCase):
    """#295: a client that resets its connection while the simulator writes to it ends that connection, not the simulator.
    The simulator's web server (sim/web/ESPAsyncWebServer.cpp) ignores SIGPIPE, which would end the program."""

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

    @fork_only
    def test_the_log_of_a_shot_longer_than_the_modules_buffer_is_whole(self):
        """The module keeps 4.5 minutes of samples before it writes the file (ShotHistoryPlugin.h)."""
        profile = {"id": "long-run", "label": "Long run", "type": "pro", "temperature": 30,
                   "phases": [self.pressure_phase(f"Part {i + 1}", "brew", 100, 1, "instant") for i in range(3)]}
        try:
            self.run_profile(profile)
            self.wait(["process.active==false"], 320, "the run ends by itself")
            saved = self.next_event("evt:history-shot-saved", 30)
        finally:
            self.remove_profile(profile["id"])
        header, samples = gm.fetch_shot(self.m, int(saved["id"]))
        self.assertFalse(header["incomplete"], header)
        self.assertGreater(header["duration_s"], 295)
        times = [s["time_ms"] for s in samples]
        self.assertLess(times[0], 1000)
        self.assertLess(max(b - a for a, b in zip(times, times[1:])), 1000)
        self.assertEqual([p["name"] for p in header["phases"]], ["Part 1", "Part 2", "Part 3"])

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

    def test_the_module_puts_the_machine_back_when_the_tools_page_is_gone(self):
        """No page selects Standby and the previous profile after this run, so the module does, a minute after its end."""
        previous = self.default_profile()["id"]
        self.select_profile(previous)
        profile = {"id": "tube-fill", "label": "[Utility] Tube fill", "type": "pro", "temperature": 20,
                   "utility": True, "phases": [
                       {"name": "Tube fill 1", "phase": "brew", "valve": 0, "duration": 2, "temperature": 0,
                        "transition": {"type": "instant", "duration": 0, "adaptive": True},
                        "pump": {"target": "flow", "pressure": 0, "flow": 2}}]}
        try:
            self.run_profile(profile)
            self.wait(["process.active==false"], 10, "the run ends by itself")
            self.wait(["mode==brew", "profile_id==tube-fill"], 3, "nobody has put the machine back yet")
            self.wait(["mode==standby", f"profile_id=={previous}"], 70, "the module puts the machine back")
            self.assertNotIn("tube-fill", [p["id"] for p in self.profiles()])
        finally:
            if "tube-fill" in [p["id"] for p in self.profiles()]:
                self.remove_profile("tube-fill")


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

    def test_a_tube_fill_starts_from_steam_by_way_of_standby(self):
        """#606: the web UI selects Standby first, which ends the steam process; then the run starts as from Standby."""
        previous = self.default_profile()["id"]
        gm.set_mode(self.m, "standby")
        self.wait(["temp<80"], 240, "the boiler is below 98 C")
        profile = {"id": "tube-fill", "label": "[Utility] Tube fill", "type": "pro", "temperature": 1, "utility": True,
                   "phases": [{"name": "Tube fill 1", "phase": "brew", "valve": 1, "duration": 2, "temperature": 0,
                               "transition": {"type": "instant", "duration": 0, "adaptive": True},
                               "pump": {"target": "flow", "pressure": 0, "flow": 2}}]}
        try:
            gm.set_mode(self.m, "steam")
            self.wait(["mode==steam", "target_temp>100"], 5, "steam heats the boiler")
            gm.set_mode(self.m, "standby")
            self.wait(["mode==standby", "process.active==false"], 3, "no steam process is left")
            reply = self.m.request("req:profiles:save", {"profile": profile}, timeout=10)
            self.assertFalse(reply.get("error"), reply)
            self.select_profile("tube-fill")
            gm.set_mode(self.m, "brew")
            self.wait(["target_temp==1", "temp<98"], 5, "the heater stays off")
            self.m.send({"tp": "req:process:activate"})
            self.wait(["process.active==true", "process.phase==Tube fill 1"], 5, "the run starts")
            self.wait(["process.active==false"], 10, "the run ends")
        finally:
            gm.set_mode(self.m, "standby")
            self.select_profile(previous)
            self.m.request("req:profiles:delete", {"id": "tube-fill"}, timeout=10)

    def test_a_tube_fill_starts_during_the_boost_and_from_standby_after_it(self):
        """#606: the web UI's Tube fill, with its 1 C target, does not wait for the boost's heat; a shot does."""
        previous = self.default_profile()["id"]
        self.select_profile(previous)
        profile = {"id": "tube-fill", "label": "[Utility] Tube fill", "type": "pro", "temperature": 1, "utility": True,
                   "phases": [{"name": "Tube fill 1", "phase": "brew", "valve": 1, "duration": 2, "temperature": 0,
                               "transition": {"type": "instant", "duration": 0, "adaptive": True},
                               "pump": {"target": "flow", "pressure": 0, "flow": 2}}]}
        gm.set_mode(self.m, "standby")
        self.wait(["temp<50"], 240, "the boiler cools in standby")
        self.set_warmup(True)
        try:
            reply = self.m.request("req:profiles:save", {"profile": profile}, timeout=10)
            self.assertFalse(reply.get("error"), reply)
            for from_standby in (False, True):
                self.brew_mode()
                self.wait(["temp>65", "temp<95", "other.gwh==true"], 60, "the boost holds shots on a hot boiler")
                if from_standby:
                    gm.set_mode(self.m, "standby")
                self.select_profile("tube-fill")
                gm.set_mode(self.m, "brew")
                self.wait(["target_temp==1", "other.gwh==false", "other.gwf==true", "temp>50"], 5, "only a flush is held")
                self.m.send({"tp": "req:process:activate"})
                self.wait(["process.active==true"], 5, "the run starts")
                self.wait(["process.active==false"], 10, "the run ends")
                gm.set_mode(self.m, "standby")
                self.select_profile(previous)
                self.wait(["mode==standby", "target_temp==0"], 5, "the heater stays off")
                self.wait(["temp<50"], 240, "the boiler cools for the next boost")
        finally:
            self.set_warmup(False)
            gm.set_mode(self.m, "standby")
            self.select_profile(previous)
            self.m.request("req:profiles:delete", {"id": "tube-fill"}, timeout=10)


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
        self.wait([f"temp<{target + 8}", "target_flow>0", "target_flow<=4"], 60, "less water near the target")
        self.wait(["other.bg.c==0", "other.bg.cr==1"], 60, "cooling ends by itself")
        # The end arrives a message ahead of its temperature, which is still the last one's, half a second older.
        status = self.status_after(0.7)
        self.assertLessEqual(status["temp"], target + 5)  # the rest of the fall comes without water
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

    def test_cooling_to_cold_starts_in_standby_and_ends_there(self):
        """#689: the cooling of the web UI's Calibration page. Nothing but its start is sent here, as with the page closed."""
        self.hot_boiler()
        gm.set_mode(self.m, "standby")
        selected, before = self.m.status()["profile_id"], set(self.newest_shot_ids())
        self.m.events.clear()
        self.m.send({"tp": "req:cool:cold"})
        self.wait(["mode==brew", "other.bg.c==2", "other.bg.cg==48", "process.active==true"], 5, "cooling runs")
        self.wait(["target_temp==20"], 5, "the heater is off")
        self.wait(["pressure>0.7"], 15, "the pump builds about 1 bar")
        _s, _h, body = self.m.http("GET", "/api/settings")
        full = float(json.loads(body)["pumpModelCoeffs"].split(",")[0])  # ml/s at 1 bar and full power
        self.wait([f"target_flow>{0.58 * full}", f"target_flow<{0.62 * full}"], 5,
                  "a run over 2 minutes is held to 60 % of the pump (#675)")
        self.wait(["temp<60"], 180, "it goes on far below the brew temperature")
        self.assertEqual(self.m.status()["other"]["bg"]["c"], 2)
        status = self.wait(["mode==standby", "process.active==false", "other.bg.cr==1"], 60, "it ends by itself, in Standby")
        self.assertLessEqual(status["temp"], 48.5)
        self.assertEqual(status["profile_id"], selected)
        self.status_after(5)
        self.assertFalse([e for e in self.m.events if e.get("tp") == "evt:history-shot-saved"])
        self.assertEqual(set(self.newest_shot_ids()), before)
        self.m.send({"tp": "req:cool:cold"})
        status = self.status_after(1.5)
        self.assertEqual((status["mode"], gm._process_active(status)), ("standby", False), "a cold boiler is not cooled")

    def test_cooling_to_cold_stopped_by_hand_goes_to_standby_and_a_picked_mode_stays(self):
        self.hot_boiler()
        self.m.send({"tp": "req:cool:cold"})
        self.wait(["other.bg.c==2"], 5, "cooling runs")
        self.m.send({"tp": "req:process:deactivate"})
        self.wait(["mode==standby", "other.bg.c==0", "other.bg.cr==5"], 5, "stopped by hand")
        self.m.send({"tp": "req:cool:cold"})
        self.wait(["other.bg.c==2"], 5, "cooling runs again")
        gm.set_mode(self.m, "steam")
        status = self.status_after(1.5)
        self.assertEqual(status["mode"], "steam")
        self.m.send({"tp": "req:cool:cold"})
        self.assertNotEqual(self.status_after(1.5)["other"]["bg"]["c"], 2, "it does not start in Steam")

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


@fork_only
class SteamRefillTests(SimTestCase):
    """GM_STEAM_REFILL (#86): in Steam the pump runs from the moment the wand's knob opens until it is shut, at the rate at
    which steam leaves; both are read from the pressure (fork/display/SteamRefill.h). At rest the pump has the settings: the
    Steam Pump Cutoff as its limit and the assist's flow. The simulated controller acts on neither and its heater asks for
    almost nothing at temperature, so the tests move its pressure reading with /sim/pressure and let it fall for steam."""

    def setUp(self):
        super().setUp()
        self.before = {"targetSteamTemp": self.get_json("/api/settings")["targetSteamTemp"]}

    def tearDown(self):
        # A boiler left at steam temperature holds the shots of the tests after this one (GM_BREW_GUARD).
        try:
            gm.set_mode(self.m, "standby")
            self.m.http("POST", "/sim/pressure?bar=0&hold=0")
            self.m.http("POST", "/api/settings", form=self.before)
            self.wait(["temp<=90"], 240, "the boiler cools in standby")
        finally:
            super().tearDown()

    def pressure(self, bar):
        status, _h, body = self.m.http("POST", f"/sim/pressure?bar={bar}&hold=1")
        self.assertEqual(status, 200, body[:200])

    def settled(self, seconds):
        deadline = time.monotonic() + seconds  # status() answers from the last frame received
        while (left := deadline - time.monotonic()) > 0:
            self.m.receive(min(left, 0.5))
        return self.m.status()

    def steam_at(self, target, bar):
        status, _h, body = self.m.http("POST", "/api/settings", form={"targetSteamTemp": target})
        self.assertEqual(status, 200, body[:200])
        self.assertEqual(self.get_json("/api/settings")["steamPumpCutoff"], 2)
        self.pressure(bar)
        gm.set_mode(self.m, "steam")
        self.wait(["mode==steam", f"temp>={target - 1}", "target_pressure==2"], 120, "at rest the limit is the setting")

    def fall(self, bar, per_second, seconds):
        """The pressure sinks as it does while steam leaves. Returns the status at the end."""
        start = time.monotonic()
        while (gone := time.monotonic() - start) < seconds:
            self.pressure(round(bar - per_second * gone, 3))
            self.m.receive(0.2)
        return self.m.status()

    def test_the_pump_runs_from_opening_the_wand_to_shutting_it(self):
        _status, headers, _body = self.m.http("GET", "/api/display/log")
        self.steam_at(155, 4.2)
        self.assertAlmostEqual(self.settled(3)["target_flow"], 0.4, places=2, msg="at rest the flow is the setting")
        self.pressure(3.4)
        self.wait(["target_pressure>=5"], 3, "a step down opens: the limit goes above the steam pressure")
        slow = self.fall(3.4, 0.12, 8)
        self.assertGreaterEqual(slow["target_pressure"], 5, "the pump stays on while the wand is open")
        self.assertLess(slow["target_flow"], 0.4, "little steam leaves: less than the setting")
        fast = self.fall(slow["pressure"] - 0.7, 0.2, 5)  # opened further
        self.assertGreater(fast["target_flow"], slow["target_flow"] + 0.05, "a faster fall is more steam")
        self.pressure(fast["pressure"] + 0.9)
        self.wait(["target_pressure==2"], 3, "a step up shuts: the setting again")
        # The display's log tells the steaming (fork/display/SteamLog.h, MachineLog.h)
        _status, _headers, log = self.m.http("GET", f"/api/display/log?since={headers['X-Log-Next']}")
        for part in (rb"Steam on, 1 s, target 155\.0 .*C/heater/bar/pump/ml/s: [\d.]+/\d+/4\.20/", rb"Steam wand open: 3\.\d+ bar", rb"Steam wand shut after \d+ s: "):
            self.assertRegex(log, part)

    def test_a_boiler_full_of_water_gets_no_more_than_the_setting(self):
        self.steam_at(150, 11.5)
        self.pressure(9)
        self.wait(["target_pressure>=10", "target_pressure<=11"], 3, "the pump works against the pressure that is there")
        self.assertLessEqual(self.fall(9, 0.4, 6)["target_flow"], 0.41)


WIDE = os.environ.get("GM_SIM_ENV", "").startswith("display-sim-wide")
# The columns of the drinks' sheet with a grinder set up, as the simulator starts: five in view, the rest a swipe further.
SHEET = ("standby", "flush", "steam", "water", "grind", "backflush", "descale", "wifi")
SHEET_X = {name: 53 + 107 * (i if i < 5 else i - 3) for i, name in enumerate(SHEET)}  # their middle is at y 104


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

    def skip_under_drinks(self):
        try:
            reply = self.m.request("req:drinks:list", timeout=5)
        except gm.GmError:
            return
        if "error" not in reply:
            self.skipTest("the drinks UI replaces this stock screen (#423); DrinksHomeTests cover its own")

    def test_a_swipe_up_opens_the_menu(self):
        self.skip_under_drinks()
        self.tap(506, 200)  # past the welcome screen
        gm.set_mode(self.m, "water")
        time.sleep(1)
        self.post("/sim/tap?x=268&y=170&tox=268&toy=60")
        time.sleep(1)
        self.wait(["mode==brew"], 5, "the menu leaves water, as the menu button does")
        self.tap(322, 95)  # water, third of the menu's four
        self.wait(["mode==water"], 5, "water from the menu a swipe opened")

    def test_the_water_button_shows_pause_while_water_runs(self):
        self.skip_under_drinks()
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
        # The drinks home (#384) covers the brew screen, and has no menu (#423): water is on its sheet.
        self.post("/sim/tap?x=268&y=40&tox=268&toy=220")
        time.sleep(1.0)
        self.tap(SHEET_X["water"], 100)
        self.wait(["mode==water"], 5, "water from the sheet")
        self.tap(430, 112)  # the action button, the same spot on every screen
        self.wait(["process.active==true"], 5, "the water button")


def save_drinks(m, drinks):
    """A save made from the list as it is now, as the web UI makes it: the module refuses one from an older list."""
    rev = m.request("req:drinks:list", timeout=10)["rev"]
    return m.request("req:drinks:save", {"drinks": drinks, "rev": rev}, timeout=10)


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
            {"id": "t-esp", "name": "Espresso", "icon": "auto", "profile": profile, "weight": 36, "after": "none"},
            {"id": "t-cap", "name": "Cappuccino", "icon": "auto", "profile": profile, "weight": 40, "after": "steam"},
        ]
        try:
            reply = save_drinks(self.m, mine)
            self.assertNotIn("error", reply)
            self.assertEqual([d["id"] for d in reply["drinks"]], ["t-esp", "t-cap"])
            self.assertEqual(reply["drinks"][1]["after"], "steam")

            reply = self.m.request("req:drinks:select", {"id": "t-cap"}, timeout=10)
            self.assertNotIn("error", reply)
            self.assertEqual(reply["selected"], "t-cap")
            self.assertEqual(self.m.request("req:drinks:select", {"id": "nope"}, timeout=10).get("error"),
                             "Drink not found")

            bad = [dict(mine[0], weight=900)]
            self.assertEqual(save_drinks(self.m, bad).get("error"),
                             "Drink weight out of range")
            unknown = [dict(mine[0], profile="no-such-profile")]
            self.assertIn("profile", save_drinks(self.m, unknown).get("error"))
            self.assertEqual([d["id"] for d in self.drinks()["drinks"]], ["t-esp", "t-cap"])  # refused saves change nothing

            # A save without a list erases nothing; one made from an older list, or with no revision, changes nothing.
            self.assertEqual(self.m.request("req:drinks:save", {}, timeout=10).get("error"), "No drinks list")
            stale = self.drinks()["rev"]
            self.assertNotIn("error", save_drinks(self.m, list(reversed(mine))))
            reply = self.m.request("req:drinks:save", {"drinks": mine, "rev": stale}, timeout=10)
            self.assertIn("reload", reply.get("error", ""))
            self.assertIn("reload", self.m.request("req:drinks:save", {"drinks": mine}, timeout=10).get("error", ""))
            self.assertEqual([d["id"] for d in self.drinks()["drinks"]], ["t-cap", "t-esp"])
        finally:
            save_drinks(self.m, before)


class DrinksScreenTest(SimTestCase):
    """What the drinks screens' tests share: taps, a pixel of the screen, and the home with a given list of drinks."""

    RING = (67 - 54, 100)  # the first drink button's ring, left edge
    STOP = (469, 104)  # the shot's stop button's red square while it runs; the graph button's centre after it

    def post(self, path):
        status, _headers, body = self.m.http("POST", path, form={})
        self.assertEqual(status, 200, body[:200])
        return body

    def tap(self, x, y, tox=None, toy=None, reads=None):
        self.post(f"/sim/tap?x={x}&y={y}" + (f"&tox={tox}&toy={toy}" if tox is not None else "")
                  + (f"&reads={reads}" if reads else ""))
        time.sleep(1.0)

    def sheet(self, action=None):
        """Pulls the sheet down and taps one of its buttons, scrolling its row where that is out of view."""
        self.tap(268, 40, 268, 220)
        if action is not None:
            if SHEET.index(action) >= 5:
                self.scroll_sheet()
            self.tap(SHEET_X[action], 100)

    def scroll_sheet(self):
        for _ in range(2):  # to its end, however far one swipe throws it
            self.tap(480, 100, 60, 100)
            time.sleep(0.8)  # it settles

    def pixel(self, x, y):
        bmp = self.post("/sim/screenshot")
        offset, width, height, bpp = struct.unpack("<I", bmp[10:14])[0], *struct.unpack("<ii", bmp[18:26]), bmp[28]
        row = (bpp // 8 * width + 3) & ~3
        y_in_file = height - 1 - y if height > 0 else y
        i = offset + y_in_file * row + x * (bpp // 8)
        b, g, r = bmp[i], bmp[i + 1], bmp[i + 2]
        return r, g, b

    def save(self, name):
        if os.environ.get("GM_SIM_SHOT_DIR"):
            with open(os.path.join(os.environ["GM_SIM_SHOT_DIR"], f"{name}.bmp"), "wb") as f:
                f.write(self.post("/sim/screenshot"))

    def dark_pixels(self, x0, y0, x1, y1):
        bmp = self.post("/sim/screenshot")
        offset, width, height, bpp = struct.unpack("<I", bmp[10:14])[0], *struct.unpack("<ii", bmp[18:26]), bmp[28]
        row = (bpp // 8 * width + 3) & ~3
        dark = 0
        for y in range(y0, y1):
            for x in range(x0, x1):
                i = offset + (height - 1 - y if height > 0 else y) * row + x * (bpp // 8)
                dark += max(bmp[i], bmp[i + 1], bmp[i + 2]) < 60
        return dark

    def colour_near(self, rgb, x0, y0, x1, y1, slack=24):
        bmp = self.post("/sim/screenshot")
        offset, width, height, bpp = struct.unpack("<I", bmp[10:14])[0], *struct.unpack("<ii", bmp[18:26]), bmp[28]
        row = (bpp // 8 * width + 3) & ~3
        for y in range(y0, y1):
            for x in range(x0, x1):
                i = offset + (height - 1 - y if height > 0 else y) * row + x * (bpp // 8)
                if all(abs(c - w) <= slack for c, w in zip((bmp[i + 2], bmp[i + 1], bmp[i]), rgb)):
                    return True
        return False

    def assert_stays_idle(self, seconds=2.0):
        # The status is cached between messages: read what arrives, so that a process the swipe started shows.
        deadline = time.monotonic() + seconds
        while (remaining := deadline - time.monotonic()) > 0:
            self.m.receive(remaining)
            self.assertFalse(gm._process_active(self.m.status()), "a process started")

    def drinks_shown(self):
        def cream(x, y):
            r, g, b = self.pixel(x, y)
            return r > 200 and g > 200 and b > 180

        # The warm drinks' ring; Info has the code's cream there too, and at the bottom left, where the drinks are black.
        return cream(*self.RING) and not cream(18, 225)

    def wait_for_drinks(self, what, seconds=3):
        """The drinks after a slide: it may still run when the tap's second is over."""
        deadline = time.monotonic() + seconds
        while not self.drinks_shown():
            self.assertLess(time.monotonic(), deadline, what)
            time.sleep(0.2)

    def home(self, drinks):
        reply = self.m.request("req:drinks:list", timeout=10)
        before, selected = reply["drinks"], reply.get("selected")

        def restore():  # saving other drinks drops the selection, so it is put back too
            save_drinks(self.m, before)
            if selected:
                self.m.request("req:drinks:select", {"id": selected}, timeout=10)

        self.addCleanup(restore)
        # A "flush recommended" error asks to confirm every start, and so does a boiler off its target (#470), which
        # it is after an earlier test's steam.
        warn = self.get_json("/api/settings")
        self.m.http("POST", "/api/settings", form={"warnFlush": 0, "warnTemperature": 0})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"warnFlush": warn["warnFlush"],
                                                                          "warnTemperature": warn["warnTemperature"]}))
        profile = before[0]["profile"]
        mine = [dict(d, profile=profile) for d in drinks]
        self.assertNotIn("error", save_drinks(self.m, mine))
        # The first test after a start comes while the start screen or the controller's update still shows, and a tap
        # then is lost.
        for text in ("Starting", "Updating the controller"):
            self.assertIsNotNone(gm.screen_wait_text(self.m, text, gone=True, timeout=60), f'"{text}" stays')
        self.tap(402, 186)  # Continue, past a first start's welcome screen
        gm.set_mode(self.m, "brew")
        deadline = time.monotonic() + 90  # the sim heats in about a minute and holds 10 s
        while not self.drinks_shown():
            self.assertLess(time.monotonic(), deadline, "the drinks never showed")
            time.sleep(2)
        # They fade in over 0.6 s, and drinks_shown() is content before the end: wait until the ring's colour stays.
        ring = None
        while ring != (ring := self.pixel(*self.RING)):
            self.assertLess(time.monotonic(), deadline, "the drinks never stopped fading in")
            time.sleep(0.3)

    def brew(self, drink=None):
        self.home([drink or {"id": "t-a", "name": "A", "weight": 36}])
        self.tap(67, 104)  # the selected default: a tap opens its brew screen
        self.tap(469, 104)  # Start
        self.wait(["process.active==true"], 5, "the shot")
        time.sleep(1.5)

    def stop(self):
        self.tap(*self.STOP)
        self.wait(["process.active==false"], 5, "the stop button")
        time.sleep(1.0)


@fork_only
@unittest.skipUnless(WIDE, "the wide display's drinks home (GM_SIM_ENV=display-sim-wide)")
class DrinksToolRunTests(DrinksScreenTest):
    """#645: a pump tool of the web UI (web/src/utils/toolProfile.js) says what runs, and shows no drink."""

    def run_tool(self, profile_id, label, utility, shown, picture, seconds=60, after_shot=False):
        if after_shot:
            self.brew()
            self.stop()
            self.assertIsNotNone(gm.screen_wait_text(self.m, "Graph", timeout=5), "the shot has no summary")
        else:
            self.home([{"id": "t-a", "name": "A", "weight": 36}])
        previous = self.default_profile()["id"]
        profile = {"id": profile_id, "label": label, "type": "pro", "temperature": 20, "utility": utility, "phases": [
            {"name": "Measure 1 bar", "phase": "brew", "valve": 0, "duration": seconds, "temperature": 0,
             "transition": {"type": "instant", "duration": 0, "adaptive": True},
             "pump": {"target": "pressure", "pressure": 1, "flow": 0}}]}
        self.assertFalse(self.m.request("req:profiles:save", {"profile": profile}, timeout=10).get("error"))

        def restore():
            self.m.send({"tp": "req:process:deactivate"})
            self.wait(["process.active==false"], 10, "the run stops")
            gm.set_mode(self.m, "standby")  # as the tool's page does after a run
            self.select_profile(previous)
            self.m.request("req:profiles:delete", {"id": profile_id}, timeout=10)

        self.addCleanup(restore)
        self.select_profile(profile_id)
        self.m.send({"tp": "req:process:activate", "ignoreWarnings": True})
        self.wait(["process.active==true"], 10, "the run starts")
        ui = gm.screen_wait_text(self.m, shown + " in progress", timeout=5)
        self.assertIsNotNone(ui, "the run is not named")
        self.assertEqual(gm.screen_find(ui, label), [], "the profile's label shows")
        self.save(picture)

    def test_a_calibration_run_says_so(self):
        self.run_tool("pump-flow-calibration-run", "[Calibration] 1 bar, 60 s", False, "Calibration", "tool-calibration", 10)
        # The module keeps the ended run until the page puts the machine back; it drops a utility one at once.
        ui = gm.screen_wait_text(self.m, "Calibration run ended", timeout=20)
        self.assertIsNotNone(ui, "the run's end is not named")
        self.assertEqual(gm.screen_find(ui, "Graph"), [], "a shot's summary shows")

    def test_a_calibration_stopped_by_hand_has_ended(self):
        """Stopped, the run is kept as the last one, and its process still calls itself active."""
        self.run_tool("pump-flow-calibration-run", "[Calibration] 1 bar, 60 s", False, "Calibration", "tool-stopped")
        self.m.send({"tp": "req:process:deactivate"})
        self.wait(["process.active==false"], 10, "the run stops")
        self.assertIsNotNone(gm.screen_wait_text(self.m, "Calibration run ended", timeout=5), "the run still shows as running")

    def test_a_calibration_shows_over_the_last_shots_summary(self):
        self.run_tool("pump-flow-calibration-run", "[Calibration] 1 bar, 60 s", False, "Calibration", "tool-after-shot",
                      after_shot=True)

    def test_the_calibrations_set_up_run_says_so(self):
        self.run_tool("pump-flow-calibration-setup", "[Calibration] Set 1 bar", True, "Calibration", "tool-setup")

    def test_the_web_uis_cooling_says_so_and_how_it_ended(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.m.send({"tp": "req:cool:cold"})
        self.wait(["other.bg.c==2"], 5, "cooling runs")
        ui = gm.screen_wait_text(self.m, "Cooling in progress", timeout=5)
        self.assertIsNotNone(ui, "the cooling is not named")
        self.assertNotEqual(gm.screen_find(ui, "Target 48\u00b0"), [], "where it ends")
        self.save("tool-cooling")
        self.m.send({"tp": "req:process:deactivate"})
        self.wait(["mode==standby"], 5, "it ends in Standby")
        ui = gm.screen_wait_text(self.m, "Cooling stopped", timeout=5)
        self.assertIsNotNone(ui, "the end is not named")
        self.save("tool-cooling-ended")

    def test_a_tube_fill_says_so(self):
        self.run_tool("tube-fill", "[Utility] Tube fill", True, "Tube fill", "tool-tube-fill")


@fork_only
@unittest.skipUnless(WIDE, "the wide display's drinks home (GM_SIM_ENV=display-sim-wide)")
class DrinksHomeTests(DrinksScreenTest):
    """#384: the wide display's home: the big number while warming, then the drinks, the swipes and the sheet."""

    def test_a_touch_that_rested_on_a_button_starts_nothing(self):
        """#519: water or a cloth on Start or on the sheet's Steam goes away after more than a second."""
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.tap(67, 104)  # its brew screen
        self.tap(*self.STOP, reads=50)  # 1.5 s on Start
        self.assert_stays_idle()
        self.tap(*self.STOP)
        self.wait(["process.active==true"], 5, "a tap on Start still brews")
        time.sleep(1.5)
        self.tap(469, 172, reads=50)  # 1.5 s below Stop, as when the touch chip reports the press beside it
        self.wait(["process.active==false"], 5, "a long touch still stops the shot")
        self.tap(268, 120, 268, 20)  # back to the drinks
        self.sheet()
        self.tap(SHEET_X["steam"], 100, reads=50)  # 1.5 s on Steam
        time.sleep(1)  # until it lifts
        self.wait(["mode==brew"], 3, "the touch that rested on Steam changed nothing")
        self.tap(SHEET_X["steam"], 100)
        self.wait(["mode==steam"], 5, "a tap on Steam still switches")

    def test_a_double_tap_on_the_last_drink_does_not_brew(self):
        # The fourth drink's column lies under Start: the tap that opens the brew screen, tapped twice, brews nothing.
        self.home([{"id": f"t-{c}", "name": c.upper(), "weight": 36} for c in "abcd"])
        self.post("/sim/tap?x=469&y=104")
        time.sleep(0.15)
        self.post("/sim/tap?x=469&y=104")
        self.assert_stays_idle()
        self.tap(469, 104)  # a later tap on Start still brews
        self.wait(["process.active==true"], 5, "the start button")
        time.sleep(1.5)
        self.tap(469, 104)  # Stop
        self.wait(["process.active==false"], 5, "the stop button")

    def test_one_tap_selects_and_opens_the_brew_screen_and_start_brews(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}, {"id": "t-b", "name": "B", "weight": 110}])
        self.tap(201, 104)
        self.assertEqual(self.m.request("req:drinks:list", timeout=10)["selected"], "t-b")
        self.assert_stays_idle()  # the tap opens the brew screen only
        r, g, b = self.pixel(469 - 30, 104)  # the start button's cream face
        self.assertTrue(r > 200 and g > 200 and b > 180, f"no start button: {(r, g, b)}")
        self.tap(268, 60)  # elsewhere: the profile's graph, over the brew screen
        self.assertFalse(self.drinks_shown(), "a tap closed the brew screen")
        r, g, b = self.pixel(469 - 30, 104)
        self.assertFalse(r > 200 and g > 200 and b > 180, "no profile graph over the start button")
        self.tap(268, 60)  # a second tap closes it
        r, g, b = self.pixel(469 - 30, 104)
        self.assertTrue(r > 200 and g > 200 and b > 180, f"the graph did not close: {(r, g, b)}")
        self.tap(268, 120, 268, 20)  # a swipe up: back to the drinks
        self.assertTrue(self.drinks_shown(), "the brew screen did not close")
        self.tap(201, 104)
        self.tap(469, 120, 469, 20)  # a swipe up, even from Start, also goes back and starts nothing
        self.assertTrue(self.drinks_shown(), "the swipe did not close the brew screen")
        self.assert_stays_idle()
        self.tap(201, 104)
        self.tap(469, 104)  # Start
        self.wait(["process.active==true"], 5, "the start button")
        time.sleep(1.5)
        self.tap(469, 104)  # Stop, where Start was
        self.wait(["process.active==false"], 5, "the stop button")

    def test_swipes_scroll_the_drinks_and_start_nothing(self):
        self.home([{"id": f"t-{c}", "name": c.upper(), "weight": 36} for c in "abcde"])
        self.tap(201, 104, 201, 230)  # a swipe down that starts on a drink opens the sheet only
        self.assert_stays_idle()
        self.tap(268, 220, 268, 30)  # closes the sheet
        self.tap(268, 200, 268, 30)  # up: nothing, there is no menu (#423)
        self.assertTrue(self.drinks_shown(), "the swipe up left the drinks")
        self.tap(400, 104, 60, 104)  # the row scrolls as far as it goes: one column, the fifth drink in the last
        time.sleep(1)  # the snap settles
        self.tap(469, 104)
        self.assertEqual(self.m.request("req:drinks:list", timeout=10)["selected"], "t-e")
        self.assert_stays_idle()
        self.tap(268, 200, 268, 30)  # its brew screen: up, back to the drinks
        self.post("/sim/tap?x=60&y=104&tox=400&toy=104")  # back to the first
        time.sleep(0.5)
        self.tap(67, 104)  # at once, while the row may still settle: the drink under the finger
        self.assertEqual(self.m.request("req:drinks:list", timeout=10)["selected"], "t-a")
        self.assert_stays_idle()
        self.tap(469, 104)  # Start, on the brew screen that tap opened
        self.wait(["process.active==true"], 5, "the tap, then Start")

    def test_a_saved_order_shows_from_its_first_drink(self):
        """#682: a row scrolled aside hid the drink that a save had moved to the front."""
        drinks = [{"id": f"t-{c}", "name": c * 3, "weight": 36} for c in "ABCDE"]
        self.home(drinks)
        self.tap(400, 100, 60, 100)  # to the end of the row
        self.assertIsNotNone(gm.screen_wait_text(self.m, "EEE", exact=True, timeout=5), "the row did not scroll")
        stored = self.m.request("req:drinks:list", timeout=10)["drinks"]
        self.assertNotIn("error", save_drinks(self.m, [stored[4], *stored[:4]]))
        time.sleep(2)
        ui, _ = gm.screen_capture(self.m)
        (first,) = gm.screen_find(ui, "EEE", exact=True)
        self.assertLess(first["x"] + first["w"] / 2, 134, "the new first drink is not in the first column")
        self.assertGreater(first["w"], 30, "the new first drink is cut off")

    def test_the_first_swipe_after_the_warm_up_shows_the_drinks(self):
        """#568: the picture the row slides with was taken while the drinks faded in, and was black."""
        self.home([{"id": f"t-{c}", "name": c.upper(), "weight": 36} for c in "abcde"])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        gm.set_mode(self.m, "standby")
        self.post("/sim/boiler?temp=55&hold=1")
        time.sleep(3)  # longer than a touch keeps the drinks up: the number shows, and the drinks fade in over it
        gm.set_mode(self.m, "brew")
        time.sleep(2)
        self.assertFalse(self.drinks_shown(), "no number while the boiler is cold")
        self.post("/sim/boiler?temp=93&hold=1")
        deadline = time.monotonic() + 30
        while not self.drinks_shown():
            self.assertLess(time.monotonic(), deadline, "the drinks never showed")
            time.sleep(0.5)
        time.sleep(1.5)  # the fade is over
        self.post("/sim/tap?x=400&y=104&tox=200&toy=104&reads=60")  # a slow swipe, looked at on its way
        time.sleep(1)
        area = (0, 60, 536, 150)
        dark = self.dark_pixels(*area)
        self.assertLess(dark, 0.97 * 536 * 90, "the drinks vanished under the finger")

    def test_swipe_down_opens_the_sheet(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.sheet("steam")
        self.wait(["mode==steam"], 5, "steam from the sheet")

    def test_the_bars_text_keeps_clear_of_the_warnings(self):
        """#579: it lay over the last of the icons beside the temperature."""
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/group?state=off"))
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        # Two icons of 20 px, the last one ends at 109.
        self.m.http("POST", "/api/settings", form={"warnFlush": 1, "warnTemperature": 1})
        green, icon = (143, 208, 124), (255, 190, 32)
        self.post("/sim/boiler?temp=86&hold=1")  # not steady at the target for 20 s after it
        time.sleep(1)
        self.post("/sim/boiler?temp=93&hold=1")
        self.post("/sim/group?state=warming&warm=790")
        time.sleep(2)
        self.assertTrue(self.colour_near(icon, 86, 2, 110, 24), "no second warning")
        self.assertFalse(self.colour_near(green, 56, 2, 112, 24), "the text lies over the warnings")
        self.assertTrue(self.colour_near(green, 114, 2, 300, 24), "no text")

    def test_the_bar_says_when_the_boiler_is_off_the_drinks_temperature(self):
        """#572: after a drink with another temperature is picked, in amber, until the boiler is there."""
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        amber, bar = (255, 176, 84), (100, 4, 280, 26)
        self.post("/sim/group?state=warm")
        self.post("/sim/boiler?temp=93&hold=1")
        time.sleep(2)
        self.assertFalse(self.colour_near(amber, *bar), "a text at the drink's temperature")
        self.post("/sim/boiler?temp=86&hold=1")
        time.sleep(2)
        self.assertTrue(self.colour_near(amber, *bar), "no text off the drink's temperature")

    def test_a_swipe_from_the_top_edge_opens_the_sheet(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.tap(150, 0, 150, 200)  # starts on the status bar, as a finger from above the panel does
        self.tap(SHEET_X["steam"], 100)
        self.wait(["mode==steam"], 5, "steam from the sheet")

    def test_flush_from_the_sheet(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.assertNotEqual(self.get_json("/api/settings").get("flushDuration", 5), 0)  # a timed flush: a tap runs it
        self.sheet()
        self.tap(SHEET_X["flush"], 100, SHEET_X["flush"], 40)  # a swipe up that starts on Flush closes the sheet and flushes nothing
        self.assert_stays_idle()
        self.sheet("flush")
        self.wait(["process.active==true"], 5, "flush from the sheet")

    def test_a_held_flush_starts_only_on_a_still_press(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        duration = self.get_json("/api/settings").get("flushDuration", 5)
        self.m.http("POST", "/api/settings", form={"flushDuration": 0})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"flushDuration": duration}))
        self.sheet()
        self.tap(SHEET_X["flush"], 100, SHEET_X["flush"], 40)  # a swipe up that starts on Flush closes the sheet and runs no pump
        self.assert_stays_idle()
        self.sheet()
        self.tap(SHEET_X["flush"], 100, reads=3)  # a quick tap: shorter than the hold
        self.assert_stays_idle()
        self.sheet()
        self.tap(SHEET_X["flush"], 100, SHEET_X["flush"], 30, reads=30)  # a slow swipe up from Flush, about 0.9 s
        self.assert_stays_idle()
        self.sheet()
        self.tap(SHEET_X["flush"], 100, reads=60)  # held about 1.8 s
        self.wait(["process.active==true"], 2, "a held flush")
        self.wait(["process.active==false"], 5, "the flush ends with the release")

    def test_descale_asks_first_and_the_drink_comes_back(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        drink_profile = self.m.status()["profile"]
        self.sheet("descale")
        self.tap(268, 100, 268, 220)  # a swipe on the question: as Cancel
        self.assert_stays_idle()
        self.sheet("descale")
        self.tap(178, 186)  # Cancel
        self.assert_stays_idle()
        self.sheet("descale")
        self.tap(358, 186)  # Start
        self.wait(["process.active==true"], 5, "the descale")
        self.assertIn("Descale", self.m.status()["profile"])
        self.m.send({"tp": "req:process:deactivate"})  # stopped halfway
        self.assert_heater_off("Stopped")
        self.tap(358, 186)  # Rinse: the tank first
        self.assert_heater_off("Rinse the tank, fill it with water.")
        self.tap(178, 186)  # Stop
        self.assert_heater_off("Close the steam wand.")
        self.tap(178, 186)  # Done
        deadline = time.monotonic() + 10
        while self.m.status()["profile"] != drink_profile:
            remaining = deadline - time.monotonic()
            self.assertGreater(remaining, 0, f"the drink's profile did not come back: {self.m.status()['profile']!r}")
            self.m.receive(min(remaining, 0.5))

    def assert_heater_off(self, text):
        """#672: a question with the steam wand open; the drink, and with it the heater, comes back only after Done."""
        self.assertIsNotNone(gm.screen_wait_text(self.m, text), f"no {text!r}")
        self.wait(["process.active==false", "target_temp==0"], 5, "the end, with no heat")
        self.m.send({"tp": "req:process:activate"})  # the brew switch: nothing
        self.assert_stays_idle()
        self.assertEqual(self.m.status()["target_temp"], 0, f"the boiler heats at {text!r}")

    def wait_for_profile(self, label, seconds=10):
        deadline = time.monotonic() + seconds
        while self.m.status()["profile"] != label:
            remaining = deadline - time.monotonic()
            self.assertGreater(remaining, 0, f"not back on {label!r}: {self.m.status()['profile']!r}")
            self.m.receive(min(remaining, 0.5))

    def test_backflush_asks_first_runs_and_resets_its_due_date(self):
        """#570: from the sheet, after a question; it runs to its end, or until Stop, and the drink comes back."""
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        drink_profile = self.m.status()["profile"]
        interval = self.get_json("/api/settings")["backflushIntervalShots"]
        self.m.http("POST", "/api/settings", form={"backflushIntervalShots": 1})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"backflushIntervalShots": interval}))
        self.tap(67, 104)
        self.tap(469, 104)  # a shot, stopped by hand: it counts
        self.wait(["process.active==true"], 5, "the shot")
        time.sleep(1.5)
        self.stop()
        self.tap(268, 200, 268, 30)  # past the summary
        self.assertTrue(self.drinks_shown(), "no drinks after the shot")
        self.assertGreaterEqual(self.get_json("/api/settings")["shotsSinceBackflush"], 1)

        def ask():
            self.sheet("backflush")

        ask()
        self.tap(268, 100, 268, 220)  # a swipe on the question: as Cancel
        self.assert_stays_idle()
        ask()
        self.tap(178, 186)  # Cancel
        self.assert_stays_idle()
        self.assertTrue(self.drinks_shown(), "Cancel did not lead to the drinks")
        ask()
        self.tap(358, 186)  # Start
        self.wait(["process.active==true"], 5, "the backflush")
        self.assertIn("Backflush", self.m.status()["profile"])
        self.assertEqual(self.get_json("/api/settings")["shotsSinceBackflush"], 0, "still due")
        time.sleep(1.5)
        self.tap(469, 104)  # Stop
        self.wait(["process.active==false"], 5, "Stop")
        self.wait_for_profile(drink_profile)
        self.assertTrue(self.drinks_shown(), "no drinks after Stop")

        ask()
        self.tap(358, 186)
        self.wait(["process.active==true"], 5, "the backflush again")
        started = time.monotonic()
        self.wait(["process.active==false"], 110, "the backflush's end")
        self.assertGreater(time.monotonic() - started, 80, "it ended before its last step")
        self.wait_for_profile(drink_profile)
        self.assertTrue(self.drinks_shown(), "no drinks after the backflush")

    def test_backflush_waits_for_a_boiler_that_is_too_hot(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        drink_profile = self.m.status()["profile"]
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.sheet("backflush")
        self.post("/sim/boiler?temp=120&hold=1")
        time.sleep(2)
        self.assertIsNotNone(gm.screen_wait_text(self.m, "The boiler is too hot."), "the question does not say why")
        self.tap(358, 186)  # Start: nothing, and nothing later
        self.assert_stays_idle()
        self.assertEqual(self.m.status()["profile"], drink_profile)

    def test_backflush_starts_during_the_boost(self):
        """#570: it needs no warm group, so it does not wait for the boost as a shot does."""
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        gm.set_mode(self.m, "standby")
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"groupWarmup": "false"}))
        self.post("/sim/boiler?temp=40&hold=1")
        self.wait(["temp<45"], 10, "a cold boiler")
        self.m.http("POST", "/api/settings", form={"groupWarmup": "true"})
        gm.set_mode(self.m, "brew")
        self.wait(["other.gwp==1", "other.gwh==true"], 10, "the boost holds shots")
        time.sleep(1)
        self.sheet("backflush")
        self.tap(358, 186)  # Start
        self.wait(["process.active==true"], 5, "the backflush")
        self.assertIn("Backflush", self.m.status()["profile"])
        self.tap(*self.STOP)
        self.wait(["process.active==false"], 5, "Stop")

    def test_a_run_from_the_sheet_shows_no_drinks_first(self):
        """#570: the drinks showed for a moment between Start and the running backflush."""
        self.home([{"id": "t-a", "name": "Nodrink", "weight": 36}])
        for action, starts in (("backflush", (358, 186)), ("descale", (358, 186)), ("flush", None)):
            with self.subTest(action):
                if starts is None:
                    self.sheet()
                    starts = (SHEET_X[action], 100)
                else:
                    self.sheet(action)
                frames = gm.screen_record(self.m, 2.5, lambda: self.tap(*starts))
                texts = [[o["text"] for o in gm.screen_texts(f)] for f in frames]
                self.wait(["process.active==true"], 5, action)
                self.assertGreater(len(texts), 1, "nothing changed on the screen")
                self.assertFalse([t for t in texts if "Nodrink" in t], texts)
                self.tap(*self.STOP)
                self.wait(["process.active==false"], 10, "the end")
                if action == "descale":
                    self.assert_heater_off("Stopped")
                    self.tap(178, 186)  # Done
                self.assertIsNotNone(gm.screen_wait_text(self.m, "Nodrink"), "no drinks after it")

    def test_the_sheet_without_a_grinder(self):
        relay = self.get_json("/api/settings")["altRelayFunction"]
        self.m.http("POST", "/api/settings", form={"altRelayFunction": 0})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"altRelayFunction": relay}))
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.sheet()
        self.scroll_sheet()
        self.tap(267, 100)  # seven buttons, the last five in view: Steam, Water, Backflush, Descale, Wi-Fi
        self.tap(358, 186)
        self.wait(["process.active==true"], 5, "the backflush")
        self.assertIn("Backflush", self.m.status()["profile"])

    def test_the_sheet_scrolls_and_opens_on_its_first_buttons(self):
        """#592: five buttons in view; a sideways swipe shows the rest, and the next time it starts over."""
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.sheet()
        first = self.post("/sim/screenshot")
        self.scroll_sheet()
        self.assertNotEqual(self.post("/sim/screenshot"), first, "the row did not move")
        self.assert_stays_idle()  # the swipe pressed none of the buttons it passed
        self.assertEqual(self.m.status()["mode"], "brew")
        self.tap(67, 180, 67, 40)  # up from a scrolled row closes the sheet
        self.assertTrue(self.drinks_shown(), "the swipe up did not close the scrolled sheet")
        self.sheet("water")
        self.wait(["mode==water"], 5, "the first buttons again")
        self.tap(268, 200, 268, 30)
        self.wait(["mode==brew"], 5, "back to the drinks")
        self.sheet()
        self.scroll_sheet()
        for _ in range(2):  # and back
            self.tap(60, 100, 480, 100)
            time.sleep(0.8)
        self.tap(SHEET_X["water"], 100)
        self.wait(["mode==water"], 5, "the first buttons after a swipe back")

    def test_choosing_a_drink_restarts_the_standby_time(self):
        """#564: a drink with the profile already selected changes nothing on the machine, but is use all the same."""
        self.home([{"id": "t-a", "name": "A", "weight": 36}, {"id": "t-b", "name": "B", "weight": 36}])
        timeout = self.get_json("/api/settings")["standbyTimeout"]
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"standbyTimeout": timeout}))
        gm.set_mode(self.m, "standby")
        gm.set_mode(self.m, "brew")
        started = time.monotonic()
        self.m.http("POST", "/api/settings", form={"standbyTimeout": 14})
        time.sleep(max(0.0, started + 9 - time.monotonic()))
        self.tap(201, 104)
        chosen = time.monotonic()
        self.wait(["mode==standby"], 25, "standby after the time")
        self.assertGreater(time.monotonic() - chosen, 12, "the drink did not restart the standby time")

    def test_descale_runs_one_tank_then_asks_to_rinse(self):
        # The one-tank descale: portions of the tank less 15 %, soaks between, then the rinse once asked, then Done.
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        drink_profile = self.m.status()["profile"]
        tank = self.get_json("/api/settings")["tankSize"]
        self.m.http("POST", "/api/settings", form={"tankSize": 500})  # 420 ml: 300 and 120
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"tankSize": tank}))
        self.assertEqual(self.get_json("/api/settings")["tankSize"], 500)
        self.m.http("POST", "/api/settings", form={"tankSize": ""})  # an emptied field
        self.assertEqual(self.get_json("/api/settings")["tankSize"], 500)
        self.post("/sim/descale?soak=3")
        self.addCleanup(lambda: self.post("/sim/descale?soak=0"))

        def phases_until_idle(timeout):
            seen = []
            deadline = time.monotonic() + timeout
            while True:
                status = self.m.status()
                process = status.get("process") or {}
                if process.get("phase") and process.get("phase") not in seen:
                    seen.append(process["phase"])
                if not process.get("active") and seen:
                    return seen
                self.assertLess(time.monotonic(), deadline, f"the program did not end: {seen}")
                self.m.receive(0.3)

        self.sheet("descale")
        self.tap(358, 186)  # Start
        self.wait(["process.active==true"], 5, "the descale")
        seen = phases_until_idle(180)
        self.assertEqual(seen[:3], ["Portion 1 of 2 \u00b7 300 ml", "Soak 1 of 1", "Portion 2 of 2 \u00b7 120 ml"], seen)
        self.assert_heater_off("Descaler done")
        reply = self.m.request("req:profiles:save", {"profile": dict(self.default_profile(), id="", label="Other")}, timeout=10)
        self.addCleanup(lambda: self.m.request("req:profiles:delete", {"id": reply["profile"]["id"]}, timeout=10))
        self.assert_heater_off("Descaler done")  # though the save read the descale's steps back
        self.tap(268, 100, 268, 220)  # a swipe: nothing
        self.assert_heater_off("Descaler done")
        self.tap(320, 186, 390, 186, reads=60)  # a slow one along Continue: nothing
        self.assert_heater_off("Descaler done")
        self.tap(358, 186)  # Continue: the rinse
        self.wait(["process.active==true"], 5, "the rinse")
        seen = phases_until_idle(180)
        self.assertEqual(seen[:3], ["Rinse 1 of 2 \u00b7 300 ml", "Pause 1 of 1", "Rinse 2 of 2 \u00b7 120 ml"], seen)
        self.assert_heater_off("Rinse done")
        self.tap(178, 186)  # Done
        self.wait(["target_temp>80"], 5, "the drink's heat")
        self.assert_stays_idle()
        self.assertTrue(self.drinks_shown(), "Done did not lead to the drinks")
        self.assertEqual(self.m.status()["profile"], drink_profile)

    def test_the_sheets_wifi_button_opens_info(self):
        """#592: Info is on the sheet; the status bar's icon only shows."""
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.tap(375, 14)  # beside the status bar's Wi-Fi icon
        self.assertTrue(self.drinks_shown(), "the status bar still opens Info")
        self.sheet("wifi")
        self.assertFalse(self.drinks_shown(), "Info did not open")
        # The welcome's code comes from the same fill; the welcome itself shows only on a fresh start.
        self.assertLess(self.dark_pixels(33, 33, 207, 207), 0.8 * 174 * 174, "Info's code is empty")
        self.tap(400, 112, 100, 112)  # sideways: Info stays
        self.assertFalse(self.drinks_shown(), "a sideways swipe closed Info")
        self.tap(268, 212)  # a tap: the drinks
        self.assertTrue(self.drinks_shown(), "Info did not lead back to the drinks")
        self.tap(385, 10, 385, 200)  # a swipe down that starts on the bar's icons: the sheet
        self.tap(SHEET_X["water"], 100)
        self.wait(["mode==water"], 5, "the sheet from a swipe begun on the icons")

    def test_no_menu_ever_and_the_sheet_holds_its_places(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.tap(268, 220, 268, 30)  # up: nothing
        self.assertTrue(self.drinks_shown(), "the swipe up left the drinks")
        self.sheet("grind")  # Grind: a grinder on the alt relay is the default
        self.wait(["mode==grind"], 5, "grind from the sheet")
        self.tap(268, 200, 268, 30)  # up: back to the drinks
        self.wait(["mode==brew"], 5, "the swipe up back to brew")
        self.assertTrue(self.drinks_shown(), "the swipe up did not lead to the drinks")

    ACTION = (469, 104)  # the mode screens' Start and Stop, where the brew screen has its own

    def mode_screen_shown(self):
        r, g, b = self.pixel(469 - 41, 104)  # the action's ring, left edge: cream on every mode screen
        return r > 200 and g > 200 and b > 180

    def test_water_and_grind_start_and_stop_in_the_drinks_look(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        for mode, active in (("water", "process.active"), ("grind", "grind_active")):
            self.sheet(mode)
            self.wait([f"mode=={mode}"], 5, f"{mode} from the sheet")
            self.assertTrue(self.mode_screen_shown(), f"no drinks-look {mode} screen")
            self.tap(469, 190, 469, 60)  # a swipe up begun on Start: back to the drinks, nothing runs
            self.wait(["mode==brew"], 5, "the swipe up")
            self.assert_stays_idle()
            self.sheet(mode)
            self.wait([f"mode=={mode}"], 5, f"{mode} again")
            self.tap(*self.ACTION)
            self.wait([f"{active}==" + ("true" if mode == "water" else "1")], 5, f"Start runs {mode}")
            self.tap(*self.ACTION)
            self.wait([f"{active}==" + ("false" if mode == "water" else "0")], 5, f"Stop ends {mode}")
            self.assert_stays_idle()  # Stop's release starts nothing
            self.tap(268, 200, 268, 30)
            self.wait(["mode==brew"], 5, "back to the drinks")

    def poured_ml(self):
        """The ml on the water screen: the number while water pours, the line under it after Stop."""
        texts = [o["text"] for o in gm.screen_texts(gm.screen_capture(self.m)[0])]
        if "ml" in texts:
            return max(int(t) for t in texts if t.isdigit())
        return next((int(t.split(" ml ")[0]) for t in texts if " ml " in t), None)

    def test_water_shows_the_ml_of_each_pour(self):
        """#677"""
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.sheet("water")
        self.wait(["mode==water"], 5, "water from the sheet")
        self.assertIsNone(self.poured_ml(), "an amount before any water")
        self.tap(*self.ACTION)
        self.wait(["process.active==true"], 5, "Start")
        time.sleep(4)
        early = self.poured_ml()
        time.sleep(4)
        late = self.poured_ml()
        self.assertGreater(early, 0)
        self.assertGreater(late, early)
        self.tap(*self.ACTION)
        self.wait(["process.active==false"], 5, "Stop")
        time.sleep(2)
        poured = self.poured_ml()
        self.assertGreaterEqual(poured, late, "the amount stays after Stop")
        self.tap(*self.ACTION)
        self.wait(["process.active==true"], 5, "Start again")
        time.sleep(1.5)
        self.assertLess(self.poured_ml(), poured, "the second pour counts from its own start")
        self.tap(*self.ACTION)
        self.wait(["process.active==false"], 5, "Stop again")
        self.tap(268, 200, 268, 30)
        self.wait(["mode==brew"], 5, "back to the drinks")

    def test_steam_shows_its_temperature_in_the_drinks_look(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        # Steam heats the boiler while the pictures are read, and over a hot boiler the big number shows, not the drinks.
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.post("/sim/boiler?temp=93&hold=1")
        self.sheet("steam")
        self.wait(["mode==steam"], 5, "steam from the sheet")
        r, g, b = self.pixel(469 - 41, 104)
        self.assertTrue(r > 200 and g > 200 and b > 180, "no ready circle on the steam screen")
        # Its temperature is set once, on the web: no minus beside the target. What runs shows in a pill under it.
        r, g, b = self.pixel(268 - 128, 182)
        self.assertTrue(max(r, g, b) < 60, f"a minus on the steam screen: {(r, g, b)}")
        self.assertTrue(self.colour_near((0x60, 0x80, 0xAA), 430, 168, 508, 180), "no steam pill under the button")
        self.tap(268, 200, 268, 30)
        self.wait(["mode==brew"], 5, "the swipe up back to brew")
        self.wait_for_drinks("steam did not lead back to the drinks")

    def test_a_tap_on_the_steam_screens_button_turns_steam_off(self):
        """#685: while the boiler heats and once steam is ready."""
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        steam_temp = self.get_json("/api/settings")["targetSteamTemp"]
        for temp, ready in ((93, False), (steam_temp, True)):
            with self.subTest(ready=ready):
                self.post("/sim/boiler?temp=93&hold=1")
                self.wait_for_drinks("the drinks before steam")
                self.sheet("steam")
                self.wait(["mode==steam"], 5, "steam from the sheet")
                self.post(f"/sim/boiler?temp={temp}&hold=1")
                self.wait([f"temp>={temp - 1}"], 10, "the boiler's temperature")
                time.sleep(1)
                r, _g, _b = self.pixel(469 - 32, 104)  # inside the ring, beside the puff: cream once ready
                self.assertEqual(r > 200, ready, f"the button's fill: {r}")
                self.tap(*self.ACTION)
                self.wait(["mode==brew"], 5, "the tap on the button turned steam off")
        self.post("/sim/boiler?temp=93&hold=1")
        self.wait_for_drinks("steam did not lead back to the drinks")


@fork_only
@unittest.skipUnless(WIDE, "the wide display's drinks shot (GM_SIM_ENV=display-sim-wide)")
class DrinksShotTests(DrinksScreenTest):
    """#385: the shot over black with a stop button, then the summary, its graph, and back home."""

    GRAPH_RING = (469 - 41, 104)  # the graph button's ring, left edge
    COFFEE = (20, 220)  # low on the left: coffee once the shot ends, black in the graph

    def test_a_shot_shows_stop_then_the_summary_then_home(self):
        self.brew()
        r, g, b = self.pixel(*self.STOP)
        self.assertTrue(r > 150 and g < 90 and b < 90, f"no red stop square: {(r, g, b)}")
        self.assertTrue(self.colour_near((0x96, 0x5C, 0x30), 430, 168, 508, 180, 30), "no Brewing pill under Stop")
        self.stop()
        r, g, b = self.pixel(*self.GRAPH_RING)
        self.assertTrue(r > 200 and g > 200 and b > 180, f"no graph button: {(r, g, b)}")
        r, g, b = self.pixel(*self.COFFEE)
        self.assertTrue(r > g > b and r > 25, f"the cup is not full of coffee: {(r, g, b)}")
        deadline = time.monotonic() + 35  # home after 30 s
        while not self.drinks_shown():
            self.assertLess(time.monotonic(), deadline, "the summary never went home")
            time.sleep(1)

    def test_the_summary_is_brown_behind_the_status_bar(self):
        self.brew()
        self.stop()
        bmp = self.post("/sim/screenshot")
        if os.environ.get("GM_SIM_SHOT_DIR"):
            with open(os.path.join(os.environ["GM_SIM_SHOT_DIR"], "summary.bmp"), "wb") as f:
                f.write(bmp)
        for x, y in ((2, 2), (268, 1), (533, 24), (150, 13)):
            r, g, b = self.pixel(x, y)
            self.assertTrue(r > g > b and r > 25, f"black behind the status bar at {(x, y)}: {(r, g, b)}")
        self.tap(268, 220, 268, 30)  # home: the screen gets its own colour back
        time.sleep(1)
        r, g, b = self.pixel(2, 2)
        self.assertTrue(r < 40 and g < 40 and b < 40, f"the status bar kept the coffee, or lost its colour: {(r, g, b)}")

    def test_only_a_tap_on_start_starts_and_stop_starts_nothing(self):
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.tap(67, 104)  # the brew screen
        self.tap(300, 104, 469, 104)  # a swipe that ends on Start
        self.assert_stays_idle()
        self.tap(469, 190, 469, 104)  # a swipe up within Start's column
        self.assert_stays_idle()
        if not self.drinks_shown():
            self.tap(268, 220, 268, 30)  # still on the brew screen: leave it
        self.tap(67, 104)
        self.tap(500, 170)  # Start's label, inside its generous area
        self.wait(["process.active==true"], 5, "a tap on Start's label")
        time.sleep(1.5)
        self.stop()
        self.assert_stays_idle(3.0)  # Stop's release lands where Start was: nothing starts

    def test_the_graph_is_one_tap_away_and_back_goes_home(self):
        self.brew()
        self.stop()
        self.tap(*self.STOP)  # Graph
        self.assertEqual(self.pixel(530, 58), (0, 0, 0))  # above the chart: black, where the summary has coffee
        self.tap(469, 104)  # Back, in the last column
        self.assertTrue(self.drinks_shown(), "Back did not go home")

    def test_a_tap_right_after_the_shot_goes_home_and_the_next_shot_starts(self):
        self.brew()
        self.stop()
        self.tap(268, 60)  # the summary, within the 4 s the controller still weighs the shot
        self.assertTrue(self.drinks_shown(), "the tap did not go home")
        time.sleep(5)  # the shot settles and is dropped
        self.tap(67, 104)
        self.tap(469, 104)  # Start
        self.wait(["process.active==true"], 5, "the next shot")
        self.stop()


@fork_only
@unittest.skipUnless(WIDE, "the drinks' boiler check (GM_SIM_ENV=display-sim-wide)")
class DrinksHotBoilerTests(DrinksScreenTest):
    """#470: a boiler too hot holds the shot and Start cools it, after a question; one off its target asks first."""

    START = (469, 104)
    CREAM = (255, 237, 210)
    ASK_BG = (8, 12, 16)  # the question's background, 0x0A0E14 on the panel
    YES = (358, 186)  # the question's second answer: Cool, or Brew now
    OK = (268, 186)  # the only answer to how the cooling ended
    BAR_TEMP = (0, 0, 60, 26)  # the status bar's temperature
    NUMBER = (100, 40, 436, 170)  # the big number, above its line

    def boiler(self, temp, hold=True):
        body = self.post(f"/sim/boiler?temp={temp}&hold={1 if hold else 0}").decode()
        if "guard=1" not in body:
            self.skipTest("built without the module's boiler check (GM_BREW_GUARD)")

    def asking(self):
        return self.colour_near(self.ASK_BG, 10, 50, 30, 70, 6)

    def bright(self, bmp, x0, y0, x1, y1):
        """Which pixels of a part of the screen are lit, as one string: the same text gives the same string."""
        offset, width, height, bpp = struct.unpack("<I", bmp[10:14])[0], *struct.unpack("<ii", bmp[18:26]), bmp[28]
        size, row = bpp // 8, (bpp // 8 * width + 3) & ~3
        lit = []
        for y in range(y0, y1, 2):
            at = offset + (height - 1 - y if height > 0 else y) * row
            lit += ["1" if max(bmp[at + x * size : at + x * size + 3]) > 90 else "0" for x in range(x0, x1)]
        return "".join(lit)

    def test_the_bar_and_the_big_number_change_together(self):
        self.boiler(93, hold=False)  # skips at once on a build without the check
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.boiler(119)
        time.sleep(2)
        pairs = []
        for step in range(14):
            self.boiler(119 - 0.3 * step)
            until = time.monotonic() + 0.9
            while time.monotonic() < until:
                bmp = self.post("/sim/screenshot")
                pairs.append((self.bright(bmp, *self.BAR_TEMP), self.bright(bmp, *self.NUMBER)))
        # A picture taken while a frame was being drawn can hold half of it: only what two in a row show counts.
        def differs(a, b, pixels):  # the big number's colour changes too, which moves a few pixels of its edges
            return sum(x != y for x, y in zip(a, b)) > pixels

        def same(a, b):
            return not differs(a[0], b[0], 0) and not differs(a[1], b[1], 200)

        steady = [pair for pair, following in zip(pairs, pairs[1:]) if same(pair, following)]
        changes = 0
        for before, after in zip(steady, steady[1:]):
            bar, number = differs(before[0], after[0], 0), differs(before[1], after[1], 200)
            self.assertEqual(bar, number, "the bar's temperature and the big number changed at different times")
            changes += number
        self.assertGreaterEqual(changes, 3, "the big number did not change")

    def test_start_cools_a_boiler_too_hot_after_a_question(self):
        self.boiler(93, hold=False)  # skips at once on a build without the check
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.boiler(125)
        time.sleep(2)
        self.tap(268, 120)  # the number: the drinks come up
        self.tap(67, 104)  # the brew screen
        self.assertTrue(self.colour_near((0xE0, 0x4A, 0x1E), 200, 160, 336, 196, 30), "the boiler's temperature is not shown")
        self.save("hot-brew")
        self.tap(*self.START)  # Cool: a question first
        self.assertTrue(self.asking(), "Cool did not ask")
        self.assertTrue(self.colour_near(self.CREAM, 300, 184, 304, 188), "#574: Cool is not the filled answer")
        self.assertFalse(self.colour_near(self.CREAM, 120, 184, 124, 188), "#574: Back is filled too")
        self.assert_stays_idle(1.0)
        self.tap(*self.YES)
        self.wait(["process.active==true"], 5, "the cooling")
        time.sleep(1.5)
        self.assertTrue(self.colour_near((0x6E, 0x9B, 0xFF), 430, 168, 508, 182, 30), "no Cooling pill under Stop")
        self.save("hot-cooling")
        self.post("/sim/boiler?temp=125&hold=0")  # the boiler falls from here
        self.wait(["process.active==false"], 60, "the cooling's end at the target")
        time.sleep(1.5)
        self.assertTrue(self.asking(), "how the cooling ended is not shown")
        self.save("hot-cooled")
        self.tap(*self.OK)
        self.assertFalse(self.asking(), "OK did not close it")
        r, g, b = self.pixel(469 - 30, 104)
        self.assertTrue(r > 200 and g > 200 and b > 180, f"#576: not back on the brew screen: {(r, g, b)}")

    def test_start_cools_from_5_degrees_over_the_target(self):
        """#580: under the 98 C limit too, where a shot would only ask."""
        self.boiler(93, hold=False)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        profile = self.m.request("req:profiles:load", {"id": self.default_profile()["id"]}, timeout=10)["profile"]
        profile.pop("id")
        profile.update(label="Sim 87", temperature=87)
        saved = self.m.request("req:profiles:save", {"profile": profile}, timeout=10)["profile"]["id"]

        def delete():  # a selected profile cannot be deleted
            self.select_profile(self.default_profile()["id"])
            self.assertNotIn("error", self.m.request("req:profiles:delete", {"id": saved}, timeout=10))

        self.addCleanup(delete)
        drinks = self.m.request("req:drinks:list", timeout=10)["drinks"]
        self.assertNotIn("error", save_drinks(self.m, [dict(d, profile=saved) for d in drinks]))
        self.boiler(91)
        time.sleep(2)
        self.tap(67, 104)  # the brew screen
        self.wait(["target_temp==87"], 5, "the drink's temperature")
        time.sleep(1)
        start = (430, 60, 508, 150)
        brew = self.bright(self.post("/sim/screenshot"), *start)
        self.boiler(93)
        time.sleep(2)
        self.save("cool-below-the-limit")
        self.assertNotEqual(brew, self.bright(self.post("/sim/screenshot"), *start), "Start is no Cool at 6 C over")
        self.tap(*self.START)
        self.assertTrue(self.asking(), "Cool did not ask")
        self.tap(*self.YES)
        self.wait(["process.active==true"], 5, "the cooling")
        time.sleep(1.5)
        self.assertTrue(self.colour_near((0x6E, 0x9B, 0xFF), 430, 168, 508, 182, 30), "no Cooling pill under Stop")
        self.stop()
        time.sleep(1)
        self.tap(*self.OK)

    def cool_from_the_brew_screen(self):
        self.tap(268, 120)  # the number: the drinks come up
        self.tap(67, 104)  # the brew screen
        self.tap(*self.START)  # Cool
        self.assertTrue(self.asking(), "Cool did not ask")
        self.tap(*self.YES)
        self.wait(["process.active==true"], 5, "the cooling")
        time.sleep(1.5)

    def test_the_countdown_is_green_only_once_a_shot_is_possible(self):
        amber, green, bar = (255, 176, 84), (143, 208, 124), (100, 2, 280, 24)
        self.boiler(93)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.addCleanup(lambda: self.post("/sim/group?state=off"))
        self.post("/sim/group?state=warming&warm=230")
        for screen in ("the drinks", "the brew screen"):
            if screen == "the brew screen":
                self.tap(67, 104)
            time.sleep(1)
            self.assertTrue(self.colour_near(green, *bar), f"{screen}: not green with only the group cold")
            self.post("/sim/group?state=warming&held=1&warm=230")
            time.sleep(1)
            self.assertTrue(self.colour_near(amber, *bar), f"{screen}: not amber while shots are held")
            self.post("/sim/group?state=warming&warm=230")
            self.boiler(85)
            time.sleep(2)
            self.assertTrue(self.colour_near(amber, *bar), f"{screen}: not amber with the boiler off its target")
            self.assertFalse(self.colour_near(green, *bar), f"{screen}: still green")
            self.boiler(93)
            time.sleep(2)

    def test_cool_works_while_the_warm_up_still_holds_shots(self):
        # Steam chosen during the boost: the warm-up's hold outlasts it, and the boiler is too hot.
        self.boiler(93, hold=False)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.post("/sim/group?state=warming&held=1")
        self.addCleanup(lambda: self.post("/sim/group?state=off"))
        self.boiler(125)
        time.sleep(2)
        self.tap(268, 120)
        self.tap(67, 104)
        r, g, b = self.pixel(469 - 30, 104)  # Cool's cream, left of the snowflake
        self.assertTrue(r > 200 and g > 200 and b > 180, f"Cool looks held: {(r, g, b)}")
        self.tap(*self.START)
        self.assertTrue(self.asking(), "Cool did nothing while the warm-up holds shots")
        self.tap(178, 186)  # Back
        self.assertFalse(self.asking(), "Back did not close the question")
        self.assert_stays_idle(1.0)

    def test_stopping_the_cooling_by_hand_asks_to_close_the_valve(self):
        self.boiler(93, hold=False)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.boiler(125)
        time.sleep(2)
        self.cool_from_the_brew_screen()
        self.tap(*self.START)  # Stop, in the same column
        self.wait(["process.active==false"], 5, "Stop")
        time.sleep(1.5)
        self.assertTrue(self.asking(), "no note after stopping the cooling")
        self.save("hot-stopped")
        self.tap(*self.OK)
        self.assertFalse(self.asking(), "OK did not close it")

    def test_a_boiler_that_does_not_fall_says_not_cooling(self):
        self.boiler(93, hold=False)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.boiler(125)  # held: as with the steam valve shut
        time.sleep(2)
        self.cool_from_the_brew_screen()
        self.wait(["process.active==false"], 40, "the cooling's end when the boiler does not fall")
        time.sleep(1.5)
        self.assertTrue(self.asking(), "no note when the boiler did not cool")
        self.save("hot-not-cooling")
        self.tap(*self.OK)

    def test_the_brew_switch_asks_off_target_and_a_second_press_brews(self):
        self.boiler(93, hold=False)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.addCleanup(lambda: self.post("/sim/switch?index=0&on=0"))
        self.m.http("POST", "/api/settings", form={"warnTemperature": 1})  # home() set it to Ignore
        self.post("/sim/group?state=warming")  # the boiler's question, not the group's
        self.addCleanup(lambda: self.post("/sim/group?state=off"))
        self.boiler(97)
        time.sleep(2)
        self.post("/sim/switch?index=0&on=1")
        time.sleep(1.5)
        self.assertTrue(self.asking(), "the brew switch did not ask")
        self.assert_stays_idle(1.0)
        self.post("/sim/switch?index=0&on=0")
        time.sleep(1.0)
        self.post("/sim/switch?index=0&on=1")  # the second press answers it
        self.wait(["process.active==true"], 5, "the second press")
        self.post("/sim/switch?index=0&on=0")
        self.wait(["process.active==false"], 5, "the switch off")

    def test_the_brew_switch_answers_the_group_then_a_warning_then_brews(self):
        # The group's question, then one activate() asks (a warning set to Error): each press answers one.
        self.boiler(93, hold=False)  # the switch's own answer needs the module's check (takeBrewAsk)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/switch?index=0&on=0"))
        self.m.http("POST", "/api/settings", form={"warnFlush": 2})  # home() restores it
        self.post("/sim/group?state=warming&warm=230&temp=86.4")  # the question shows the estimate and the countdown
        self.addCleanup(lambda: self.post("/sim/group?state=off"))

        def press():
            self.post("/sim/switch?index=0&on=0")
            time.sleep(0.5)
            self.post("/sim/switch?index=0&on=1")
            time.sleep(1.5)

        press()
        self.assertTrue(self.asking(), "the first press did not ask about the group")
        self.save("group-question")
        press()
        self.assertTrue(self.asking(), "the second press did not ask about the warning")
        self.assert_stays_idle(1.0)
        press()
        self.wait(["process.active==true"], 5, "the third press")
        self.post("/sim/switch?index=0&on=0")
        self.wait(["process.active==false"], 5, "the switch off")

    def test_a_boiler_off_its_target_asks_once_before_the_shot(self):
        self.boiler(93, hold=False)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.post("/sim/group?state=warming")  # the group's own question gives way to the boiler's
        self.addCleanup(lambda: self.post("/sim/group?state=off"))
        self.m.http("POST", "/api/settings", form={"warnTemperature": 1})  # home() set it to Ignore
        self.boiler(97)  # the shot's 93 C is 4 C off, under the 98 C limit
        time.sleep(2)
        self.tap(67, 104)
        self.tap(*self.START)
        self.assertTrue(self.asking(), "Start did not ask")
        self.save("hot-off-target")
        self.assert_stays_idle(1.0)
        self.tap(*self.YES)  # Brew now
        self.wait(["process.active==true"], 5, "Brew now")
        time.sleep(1.0)
        self.stop()

    def test_the_off_target_question_closes_once_the_boiler_is_there(self):
        self.boiler(93, hold=False)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/boiler?temp=93&hold=0"))
        self.m.http("POST", "/api/settings", form={"warnTemperature": 1, "warnFlush": 1})  # home() restores both
        self.boiler(97)
        time.sleep(2)
        self.tap(67, 104)
        self.tap(*self.START)
        self.assertTrue(self.asking(), "Start did not ask")
        self.boiler(93)  # at the drink's temperature: the question's reason is gone
        deadline = time.monotonic() + 5
        while self.asking() and time.monotonic() < deadline:
            time.sleep(0.3)
        self.assertFalse(self.asking(), "the question stayed after the boiler reached its target")
        self.assert_stays_idle(1.0)


@fork_only
@unittest.skipUnless(WIDE, "the drinks' grind step (GM_SIM_ENV=display-sim-wide)")
class DrinksGrindTests(DrinksScreenTest):
    """#424: a drink that grinds first grinds on the first press and brews only on a new one."""

    START = (469, 104)  # Start, and Stop in the same place

    def switch(self, on):
        status, _headers, body = self.m.http("POST", f"/sim/switch?index=0&on={int(on)}")
        self.assertEqual(status, 200, body)
        time.sleep(1.0)

    def tearDown(self):
        try:
            self.switch(False)
        finally:
            super().tearDown()

    def grind_drink(self):
        # A grinder on the alt relay is the default setting, so the sim can grind.
        self.home([{"id": "t-g", "name": "G", "weight": 36, "grind": True}])
        self.assertTrue(self.m.request("req:drinks:list", timeout=10).get("grindAvailable"))

    def test_start_grinds_then_start_brews(self):
        self.grind_drink()
        self.tap(67, 104)  # the brew screen
        self.tap(*self.START)
        self.wait(["grind_active==1"], 5, "Start grinds first")
        self.tap(*self.START)  # Stop
        self.wait(["grind_active==0"], 5, "Stop ends the grind")
        self.assert_stays_idle()
        self.tap(*self.START)
        self.wait(["process.active==true"], 5, "the next Start brews")
        self.assertEqual(self.m.status().get("grind_active"), 0)
        self.tap(*self.START)  # Stop the brew
        self.wait(["process.active==false"], 5, "the stop button")

    def set_group(self, query):
        self.post(f"/sim/group?{query}")
        self.addCleanup(lambda: self.post("/sim/group?state=off"))
        time.sleep(1)

    def asking(self):
        r, g, b = self.pixel(178, 186)  # the question's filled Wait
        return r > 200 and g > 200 and b > 180

    def brew_screen_after_grind(self):
        # The status says that the grind is over before the screen does: until then Start is still Stop, and a swipe up is
        # ignored.
        deadline = time.monotonic() + 5
        while self.pixel(*self.START)[0] > 100:  # Stop's red square; Start's black triangle is there next
            self.assertLess(time.monotonic(), deadline, "Stop still shows after the grind")
            time.sleep(0.2)

    def test_a_drink_that_grinds_asks_before_the_grind_while_the_group_warms(self):
        self.grind_drink()
        self.set_group("state=warming")
        self.tap(67, 104)
        self.tap(*self.START)
        self.assertTrue(self.asking(), "Start ground without asking")
        self.assertEqual(self.m.status().get("grind_active"), 0)
        self.tap(178, 186)  # Wait
        self.assert_stays_idle()
        self.assertEqual(self.m.status().get("grind_active"), 0)
        self.tap(*self.START)
        self.assertTrue(self.asking(), "the second Start did not ask")
        self.tap(358, 186)  # Brew now
        self.wait(["grind_active==1"], 5, "Brew now grinds first")
        self.wait(["grind_active==0"], 40, "the grind runs its time")
        self.brew_screen_after_grind()
        self.tap(*self.START)
        self.assertFalse(self.asking(), "the brew after the grind asked again")
        self.wait(["process.active==true"], 5, "the brew after the grind")
        self.tap(*self.START)
        self.wait(["process.active==false"], 5, "the stop button")

    def test_brew_now_before_a_grind_does_not_carry_to_another_drink(self):
        self.home([{"id": "t-g", "name": "G", "weight": 36, "grind": True}, {"id": "t-b", "name": "B", "weight": 36}])
        self.set_group("state=warming")
        self.tap(67, 104)
        self.tap(*self.START)
        self.tap(358, 186)  # Brew now
        self.wait(["grind_active==1"], 5, "Brew now grinds first")
        self.wait(["grind_active==0"], 40, "the grind runs its time")
        self.brew_screen_after_grind()
        self.tap(268, 200, 268, 30)  # up: the drinks, and another drink instead of the ground coffee's
        deadline = time.monotonic() + 5  # a slow runner may still be sliding the brew screen away
        while not self.drinks_shown():
            self.assertLess(time.monotonic(), deadline, "the swipe up did not reach the drinks")
            time.sleep(0.5)
        self.tap(201, 104)  # selects B and opens its brew screen
        deadline = time.monotonic() + 5
        while self.drinks_shown():
            self.assertLess(time.monotonic(), deadline, "B's brew screen did not open")
            time.sleep(0.5)
        time.sleep(1.0)  # its slide down ends
        self.tap(*self.START)
        self.assertTrue(self.asking(), "the other drink brewed on the grind's answer")
        self.tap(178, 186)  # Wait
        self.assert_stays_idle()

    def test_start_waits_while_the_boost_holds_shots(self):
        self.grind_drink()
        self.set_group("state=warming&held=1&boost=90")
        self.tap(67, 104)
        self.tap(*self.START)
        self.assertFalse(self.asking(), "the boost asked instead of holding")
        self.assert_stays_idle()
        self.assertEqual(self.m.status().get("grind_active"), 0)
        r, g, b = self.pixel(*self.START)
        self.assertLess(r, 200, f"Start does not look held: {(r, g, b)}")
        self.assertTrue(self.colour_near((0xFF, 0xB0, 0x54), 190, 4, 280, 22), "no Boost in the status bar")

    def test_a_switch_left_on_never_brews(self):
        self.grind_drink()
        self.switch(True)
        self.wait(["grind_active==1"], 5, "the switch grinds first")
        self.tap(*self.START)  # the grind ends with the switch still on
        self.wait(["grind_active==0"], 5, "Stop ends the grind")
        self.assert_stays_idle(3.0)
        self.switch(False)
        self.assert_stays_idle()
        self.switch(True)
        self.wait(["process.active==true"], 5, "off and on again brews")
        self.assertEqual(self.m.status().get("grind_active"), 0)


@fork_only
@unittest.skipUnless(WIDE, "the drinks' after-shot steps (GM_SIM_ENV=display-sim-wide)")
class DrinksAfterShotTests(DrinksScreenTest):
    """#386: a cappuccino steams after its shot and goes back to brew after ten minutes."""

    def test_a_cappuccino_steams_then_goes_back_to_brew_quietly(self):
        # Boiler Fill on: going back to brew by itself holds its pump run until the screen is touched.
        fill = self.get_json("/api/settings").get("boilerFillActive", False)
        self.m.http("POST", "/api/settings", form={"boilerFillActive": "true"})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"boilerFillActive": str(fill).lower()}))
        self.brew({"id": "t-c", "name": "Cappuccino", "weight": 10, "after": "steam"})
        self.wait(["process.active==false"], 120, "the shot ends by itself")
        self.wait(["mode==steam"], 5, "steam after the cappuccino")
        time.sleep(1)  # the summary, coffee low on the left, stays on top of the steam screen
        self.assertGreater(sum(self.pixel(20, 220)), 40, "the steam screen covered the summary")
        time.sleep(6)  # then the steam screen, as the next step
        if os.environ.get("GM_SIM_SHOT_DIR"):
            with open(os.path.join(os.environ["GM_SIM_SHOT_DIR"], "after-cappuccino.bmp"), "wb") as f:
                f.write(self.post("/sim/screenshot"))
        self.assertLessEqual(sum(self.pixel(20, 220)), 40, "the summary still covers the steam screen")
        self.wait(["mode==brew"], 610, "back to brew ten minutes later")
        self.assert_stays_idle(4.0)  # no fill with nobody there
        self.tap(268, 230)  # any touch
        self.wait(["process.active==true"], 5, "the held boiler fill on the touch")
        self.wait(["process.active==false"], 15, "the fill ends")

    def test_the_brew_switch_runs_the_held_fill_then_the_shot(self):
        fill = self.get_json("/api/settings").get("boilerFillActive", False)
        self.m.http("POST", "/api/settings", form={"boilerFillActive": "true"})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"boilerFillActive": str(fill).lower()}))
        self.addCleanup(lambda: self.m.http("POST", "/sim/switch?index=0&on=0"))
        warn = self.get_json("/api/settings")["warnFlush"]  # a "flush recommended" error would ask to confirm the shot
        self.m.http("POST", "/api/settings", form={"warnFlush": 0})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"warnFlush": warn}))
        self.brew({"id": "t-c", "name": "Cappuccino", "weight": 10, "after": "steam"})
        self.wait(["process.active==true"], 1, "the shot")
        self.wait(["process.active==false"], 120, "the shot ends by itself")
        self.wait(["mode==steam"], 5, "steam after the cappuccino")
        self.wait(["mode==brew"], 610, "back to brew ten minutes later")
        self.assert_stays_idle(3.0)
        # From steam temperature: a module that checks the boiler (#470) holds a shot until it is back under the limit.
        deadline = time.monotonic() + 60
        while self.m.status().get("temp", 0) > 96:
            self.assertLess(time.monotonic(), deadline, "the boiler never fell back from steam")
            self.m.receive(1.0)
        status, _headers, body = self.m.http("POST", "/sim/switch?index=0&on=1")  # the brew switch, no touch
        self.assertEqual(status, 200, body)
        fill = self.wait(["process.active==true"], 5, "the switch starts the held fill")
        self.assertIsNone((fill.get("process") or {}).get("stage"), "the shot came before the fill")
        # The fill runs its time (a pump run, no brew stage), then the shot follows on its own.
        deadline = time.monotonic() + 20
        stage = None
        while time.monotonic() < deadline and stage not in ("brew", "infusion"):
            self.m.receive(0.5)
            stage = (self.m.status().get("process") or {}).get("stage")
        self.assertIn(stage, ("brew", "infusion"), "no shot after the fill")
        self.m.http("POST", "/sim/switch?index=0&on=0")
        self.wait(["process.active==false"], 5, "the switch off stops the shot")

    def test_a_cappuccino_stopped_by_hand_offers_steam(self):
        self.brew({"id": "t-c", "name": "Cappuccino", "weight": 36, "after": "steam"})
        time.sleep(8)  # longer than a mistaken start
        self.stop()
        time.sleep(2)
        self.assertEqual(self.m.status()["mode"], "brew", "a shot stopped by hand switched to steam")
        r, g, b = self.pixel(469, 104 - 30)  # inside the button, above the puff: filled cream, where Graph is a ring
        self.assertTrue(r > 200 and g > 200 and b > 180, "no Steam button on the summary")
        self.assertGreater(self.dark_pixels(469 - 26, 104 - 26, 469 + 26, 104 + 26), 100, "no puff on the Steam button")
        self.tap(469, 104)
        self.wait(["mode==steam"], 5, "Steam on the summary")
        gm.set_mode(self.m, "brew")


# The settings page's own save code (web/src/pages/Settings/settingsForm.js): what the stale page below sends.
SETTINGS_FORM_JS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "web", "src", "pages",
                                "Settings", "settingsForm.js")
SAVE_BODY_JS = """
const { buildSubmitFormData, changedFields } = await import(process.argv[1]);
const { form, loaded } = JSON.parse(await new Response(process.stdin).text());
console.log(JSON.stringify(Object.fromEntries(buildSubmitFormData(changedFields(form, loaded, new Set()), false))));
"""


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


@fork_only
@unittest.skipUnless(WIDE, "the wide display's drinks UI (GM_SIM_ENV=display-sim-wide)")
class RemoteScreenTests(DrinksScreenTest):
    """The screen read and touched over the web server, as a test of the real display does (fork/display/RemoteScreen.h)."""

    DRINKS = [{"id": "t-a", "name": "Alpha", "weight": 36}, {"id": "t-b", "name": "Beta", "weight": 110}]

    def shown(self):
        return [o["text"] for o in gm.screen_texts(gm.screen_capture(self.m)[0])]

    def test_the_texts_are_the_ones_that_show(self):
        self.home(self.DRINKS)
        ui, _bmp = gm.screen_capture(self.m)
        self.assertTrue(ui["drawn"])
        shown = [o["text"] for o in gm.screen_texts(ui)]
        self.assertIn("Alpha", shown)
        self.assertIn("Beta", shown)
        under = [o["text"] for o in gm.screen_texts(ui, hidden=True) if not o["shown"]]
        self.assertTrue(under, "the screen under the drinks has texts, and none is marked as covered")
        self.assertFalse(set(under) & {"Alpha", "Beta"})

    def test_the_picture_is_the_frame_the_texts_are_from(self):
        self.home(self.DRINKS)
        ui, bmp = gm.screen_capture(self.m, picture=True)
        self.assertEqual(bmp[:2], b"BM")
        offset, width, height, bits = struct.unpack_from("<I", bmp, 10)[0], *struct.unpack_from("<ii", bmp, 18), bmp[28]
        self.assertEqual((width, height, bits), (ui["width"], -ui["height"], 16))
        self.assertEqual(len(bmp), offset + width * 2 * ui["height"])
        x, y = 67 - 30, 100  # the first drink button's cream face
        pixel = struct.unpack_from("<H", bmp, offset + (y * width + x) * 2)[0]
        mine = ((pixel >> 11) * 255 // 31, (pixel >> 5 & 63) * 255 // 63, (pixel & 31) * 255 // 31)
        for got, wanted in zip(mine, self.pixel(x, y)):  # the simulator's own picture
            self.assertAlmostEqual(got, wanted, delta=8)

    def test_a_tap_on_a_drinks_name_opens_it(self):
        self.home(self.DRINKS)
        ui, _bmp = gm.screen_capture(self.m)
        (name,) = gm.screen_find(ui, "Beta")
        gm.screen_tap(self.m, *gm.screen_press_point(ui, name))  # the picture over the name, not the name
        self.assertIsNotNone(gm.screen_wait_text(self.m, "Brew", timeout=5), self.shown())
        self.assertEqual(self.m.request("req:drinks:list", timeout=10)["selected"], "t-b")
        self.assert_stays_idle()

    def test_a_swipe_pulls_the_sheet_down(self):
        self.home(self.DRINKS)
        gm.screen_tap(self.m, 268, 40, 268, 220)
        self.assertIsNotNone(gm.screen_wait_text(self.m, "Flush", timeout=5), self.shown())
        self.assertIn("Steam", self.shown())
        gm.screen_tap(self.m, 268, 200, 268, 20)
        self.assertIsNotNone(gm.screen_wait_text(self.m, "Flush", gone=True, timeout=5), self.shown())

    def test_a_recording_holds_every_screen_on_the_way(self):
        self.home(self.DRINKS)
        gm.screen_tap(self.m, 268, 40, 268, 220)  # the sheet
        ui = gm.screen_wait_text(self.m, "Water", timeout=5)
        self.assertIsNotNone(ui, self.shown())
        (water,) = gm.screen_find(ui, "Water", exact=True)
        point = gm.screen_press_point(ui, water)
        frames = gm.screen_record(self.m, 2.5, lambda: gm.screen_tap(self.m, *point))
        texts = [[o["text"] for o in gm.screen_texts(f)] for f in frames]
        self.assertIn("Flush", texts[0], "the first frame is what showed as the recording began: the sheet")
        self.assertIn("Start", texts[-1], "the last frame is the water screen")
        self.assertNotIn("Flush", texts[-1])
        self.assertEqual(sorted(f["ms"] for f in frames), [f["ms"] for f in frames])
        self.assertLess(frames[-1]["ms"] - frames[0]["ms"], 3500)
        self.wait(["mode==water"], 5, "a tap on the sheet's Water")

    def test_info_names_the_build(self):
        info = self.get_json("/api/display/info")
        self.assertEqual((info["width"], info["height"], info["touch"]), (536, 240, True))
        self.assertIn("elfSha256", info)


PANEL = os.environ.get("GM_SIM_ENV") == "display-sim-wide-panel"


@fork_only
@unittest.skipUnless(PANEL, "the wide display's own driver on a stand-in panel (GM_SIM_ENV=display-sim-wide-panel)")
class PanelDriverTests(DrinksScreenTest):
    """#629: what the wide display's driver puts on its panel by itself, under a finger and after it has lifted.

    The pictures are the ones the driver wrote, a quarter as wide and as high, so every step of a slide is in them.
    """

    DRINKS = [{"id": f"t-{c}", "name": c.upper() * 3, "weight": 36} for c in "abcdefgh"]
    GRID = 4
    WIDTH, HEIGHT = 536 // GRID, 240 // GRID
    BELOW_BAR = 36 // GRID  # the status bar's clock changes by itself

    def pictures(self, action, settle=1.5):
        """The pictures the panel showed from just before `action()` until `settle` seconds after it."""
        self.post("/sim/panel/record?on=1")
        action()
        time.sleep(settle)
        self.post("/sim/panel/record?on=0")
        _status, _headers, data = self.m.http("GET", "/sim/panel/record", timeout=30)
        size = 4 + self.WIDTH * self.HEIGHT * 2
        self.assertEqual(len(data) % size, 0)
        return [data[i + 4:i + size] for i in range(0, len(data), size)]

    def differs(self, a, b):
        """How many of the pixels below the status bar differ between two pictures."""
        first = self.BELOW_BAR * self.WIDTH * 2
        return sum(a[i:i + 2] != b[i:i + 2] for i in range(first, len(a), 2))

    def now(self):
        """The panel as it stands."""
        return self.pictures(lambda: None, settle=0.3)[-1]

    def shown(self):
        return [o["text"] for o in gm.screen_texts(gm.screen_capture(self.m)[0])]

    def steps(self, pictures):
        """Each picture's difference from the first, without repeats that follow each other."""
        series = [self.differs(pictures[0], p) for p in pictures]
        return [v for i, v in enumerate(series) if i == 0 or v != series[i - 1]]

    def test_the_sheet_comes_down_with_the_finger(self):
        self.home(self.DRINKS)
        pictures = self.pictures(lambda: gm.screen_tap(self.m, 268, 40, 268, 220, 600))
        steps = self.steps(pictures)
        self.assertGreater(len(steps), 10, f"the sheet did not move with the finger: {steps}")
        self.assertGreater(steps[-1], 1000, steps)
        self.assertIn("Flush", self.shown())
        # and it is the sheet LVGL has too: a tap on it lands on its button
        gm.screen_tap(self.m, *gm.screen_press_point(*self.found("Water")))
        self.wait(["mode==water"], 5, "a tap on the sheet's Water")

    def found(self, text):
        ui = gm.screen_capture(self.m)[0]
        (label,) = gm.screen_find(ui, text, exact=True)
        return ui, label

    def test_no_drinks_show_between_the_sheet_and_the_water_screen(self):
        """#612: the panel went sheet, drinks, water."""
        self.home(self.DRINKS)
        drinks = self.now()
        gm.screen_tap(self.m, 268, 40, 268, 220, 600)
        time.sleep(1.5)
        self.addCleanup(lambda: gm.set_mode(self.m, "brew"))
        point = gm.screen_press_point(*self.found("Water"))
        pictures = self.pictures(lambda: gm.screen_tap(self.m, *point), settle=2.5)
        self.wait(["mode==water"], 5, "a tap on the sheet's Water")
        self.assertGreater(len(pictures), 1, "the panel never changed")
        nearest = min(self.differs(drinks, p) for p in pictures)
        self.assertGreater(nearest, 200, "the drinks showed on the way to the water screen")

    def test_a_sheet_let_go_near_the_top_goes_back(self):
        self.home(self.DRINKS)
        before = self.now()
        pictures = self.pictures(lambda: gm.screen_tap(self.m, 268, 40, 268, 90, 700))
        steps = self.steps(pictures)
        self.assertGreater(max(steps), 100, f"the sheet never came down: {steps}")
        self.assertEqual(self.differs(before, pictures[-1]), 0, f"the drinks are not back as they were: {steps}")
        self.assertNotIn("Flush", self.shown())
        self.tap(67, 104)  # and the touch is read again: a drink opens
        self.assertIn("Brew", self.shown())

    def test_the_row_moves_with_the_finger_and_a_second_swipe_is_taken(self):
        self.home(self.DRINKS)
        self.assertIn("AAA", self.shown())
        pictures = self.pictures(lambda: gm.screen_tap(self.m, 450, 104, 150, 104, 500))
        self.assertGreater(len(self.steps(pictures)), 10, "the row did not move with the finger")
        # The driver leaves the row's picture standing; the drinks under it are in their new places a moment later.
        self.assertIsNotNone(gm.screen_wait_text(self.m, "EEE", exact=True, timeout=5), "the row is where it was")
        self.assertNotIn("AAA", self.shown())
        still = self.now()
        self.assertEqual(self.differs(pictures[-1], still), 0, "the row jumped after it had stopped")
        gm.screen_tap(self.m, 450, 104, 150, 104, 300)
        self.assertIsNotNone(gm.screen_wait_text(self.m, "HHH", exact=True, timeout=5), "the second swipe was not taken")

    def test_a_tap_slides_the_brew_screen_in_and_a_swipe_up_slides_it_out(self):
        self.home(self.DRINKS)
        drinks = self.now()
        pictures = self.pictures(lambda: gm.screen_tap(self.m, 67, 104))
        self.assertGreater(len(self.steps(pictures)), 5, "the brew screen came at once, with no slide")
        self.assertIn("Brew", self.shown())
        pictures = self.pictures(lambda: gm.screen_tap(self.m, 268, 200, 268, 40, 600))
        steps = self.steps(pictures)
        self.assertGreater(len(steps), 10, f"the brew screen did not move with the finger: {steps}")
        self.assertNotIn("Brew", self.shown())
        self.assertEqual(self.differs(drinks, pictures[-1]), 0, "the drinks are not back as they were")

    def test_a_swipe_up_let_go_at_once_stays_on_the_brew_screen(self):
        self.home(self.DRINKS)
        self.tap(67, 104)
        brew = self.now()
        pictures = self.pictures(lambda: gm.screen_tap(self.m, 268, 200, 268, 170, 700))
        self.assertGreater(max(self.steps(pictures)), 0, "nothing moved")
        self.assertEqual(self.differs(brew, pictures[-1]), 0, "the brew screen is not back as it was")
        self.assertIn("Brew", self.shown())


if __name__ == "__main__":
    unittest.main()



@fork_only
@unittest.skipUnless(WIDE, "the wide display's drinks UI (GM_SIM_ENV=display-sim-wide)")
class DrinksNoStockScreenTests(DrinksScreenTest):
    """No upstream screen shows in the drinks UI (Petr, 2026-12-24): the welcome, standby with its faults, Info, a
    cleaning program and the warning question all have drinks versions over them."""

    def assert_covered(self, what, seconds=1.5):
        deadline = time.monotonic() + seconds
        while True:
            status, _h, body = self.m.http("GET", "/sim/screen")
            self.assertEqual(status, 200, body[:200])
            self.assertIn("covered=1", body.decode(), f"{what}: a stock screen shows ({body.decode().strip()})")
            if time.monotonic() >= deadline:
                return
            time.sleep(0.25)

    def test_a_12_hour_clock_shows_whole_on_standby(self):
        was = self.get_json("/api/settings").get("clock24hFormat", True)
        self.m.http("POST", "/api/settings", form={"clock24hFormat": "false"})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"clock24hFormat": "true" if was else "false"}))
        gm.set_mode(self.m, "standby")
        self.addCleanup(lambda: gm.set_mode(self.m, "brew"))
        time.sleep(2)
        lit = [x for x in range(0, 536, 2) if self.colour_near((0x5E, 0x5A, 0x52), x, 60, x + 2, 180, slack=30)]
        self.assertTrue(lit, "no dim clock on standby")
        self.assertGreater(lit[0], 10, "the clock runs off the left edge")
        self.assertLess(lit[-1], 526, "the clock runs off the right edge")
        self.assertGreater(lit[-1] - lit[0], 300, "the clock is cut short: no AM or PM?")

    def test_the_clock_shows_in_brew_after_a_while_without_use(self):
        """#604: the clock comes over the drinks, the machine stays on, and a touch only brings the drinks back."""
        def clock_shown():
            # Dim digits, and nothing bright, as every other screen has.
            return (self.colour_near((0x5E, 0x5A, 0x52), 60, 60, 476, 180, slack=6)
                    and not self.colour_near((0xFF, 0xED, 0xD2), 0, 0, 536, 240, slack=60))

        def wait_for_clock(seconds):
            deadline = time.monotonic() + seconds
            while not clock_shown():
                self.assertLess(time.monotonic(), deadline, "the clock never showed")
                time.sleep(0.5)

        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/clock?after=0"))
        self.post("/sim/clock?after=6")
        self.tap(67, 104)  # the drink's brew screen
        self.tap(268, 100, 268, 20)  # and back
        self.assertTrue(self.drinks_shown(), "the clock came before its time")
        wait_for_clock(15)
        if os.environ.get("GM_SIM_SHOT_DIR"):
            with open(os.path.join(os.environ["GM_SIM_SHOT_DIR"], "idle-clock.bmp"), "wb") as f:
                f.write(self.post("/sim/screenshot"))
        self.wait(["mode==brew", "target_temp>0"], 5, "the heating stays on under the clock")
        self.tap(67, 104)  # on the drink under the clock
        self.assertTrue(self.drinks_shown(), "a touch did not bring the drinks back, or it opened one")
        self.assert_stays_idle(1.0)
        self.tap(67, 104)
        self.tap(469, 104)  # Start
        self.wait(["process.active==true"], 5, "the shot")
        time.sleep(8)
        self.assertFalse(clock_shown(), "the clock covered a running shot")
        self.stop()
        wait_for_clock(20)  # over the shot's summary too
        gm.set_mode(self.m, "standby")
        time.sleep(1.5)
        self.assertTrue(clock_shown(), "no clock on standby")
        self.tap(268, 100)
        self.wait(["mode==brew"], 5, "on standby a touch wakes the machine")

    def test_a_fault_ends_the_shot_and_says_what_to_do(self):
        # Every fault that stops shots shows its name in red and one step under it, in the clock's place.
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.addCleanup(lambda: self.post("/sim/controller/error?code=0"))
        self.tap(67, 104)
        self.tap(469, 104)  # Start
        self.wait(["process.active==true"], 5, "the start button")
        for code, name in ((64, "pump"), (65, "boiler"), (4, "temperature"), (66, "pressure")):
            self.post(f"/sim/controller/error?code={code}")
            time.sleep(1.5)
            if os.environ.get("GM_SIM_SHOT_DIR"):
                with open(os.path.join(os.environ["GM_SIM_SHOT_DIR"], f"fault-{name}.bmp"), "wb") as f:
                    f.write(self.post("/sim/screenshot"))
            self.assert_covered(f"the {name} fault")
            self.assertTrue(self.colour_near((0xFF, 0x6A, 0x4D), 40, 80, 496, 110, slack=40), f"no red {name} title")
            self.assertTrue(self.colour_near((0xFF, 0xF4, 0xE6), 40, 125, 496, 200, slack=30), f"no {name} step")
            self.post("/sim/controller/error?code=0")
            time.sleep(0.5)
        self.wait(["process.active==false"], 5, "the fault did not end the shot")

    def test_no_stock_screen_ever_shows(self):
        self.m.http("POST", "/api/settings", form={"setupDone": "false"})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"setupDone": "true"}))
        time.sleep(1)
        self.assert_covered("the welcome")
        self.m.http("POST", "/api/settings", form={"setupDone": "true"})
        time.sleep(1)
        self.assert_covered("standby after the welcome")
        self.post("/sim/controller/error?code=64")
        time.sleep(1)
        self.assert_covered("a fault")
        self.post("/sim/controller/error?code=0")
        self.post("/sim/controller/autotune?step=1")
        time.sleep(1)
        self.assert_covered("the autotune's result")
        self.post("/sim/controller/restart?down=3000")
        time.sleep(1)
        self.assert_covered("waiting for the controller")
        time.sleep(4)
        self.home([{"id": "t-a", "name": "A", "weight": 36}])
        self.assert_covered("the drinks")
        self.sheet("wifi")
        self.assert_covered("Info")
        self.tap(268, 120, 268, 20)  # up: back
        self.assertTrue(self.drinks_shown(), "Info did not lead back to the drinks")
        self.sheet("descale")  # Descale, then Start
        self.tap(358, 186)
        self.wait(["process.active==true"], 5, "the descale")
        self.assert_covered("the descale")
        self.m.send({"tp": "req:process:deactivate"})
        time.sleep(2)
        self.assert_covered("after the descale")
        warn = self.get_json("/api/settings")["warnTemperature"]
        self.m.http("POST", "/api/settings", form={"warnTemperature": 2})
        self.addCleanup(lambda: self.m.http("POST", "/api/settings", form={"warnTemperature": warn}))
        gm.set_mode(self.m, "standby")
        time.sleep(1)
        gm.set_mode(self.m, "brew")
        time.sleep(1)
        self.tap(67, 104)
        self.tap(469, 104)
        self.assert_covered("the warning question")
        self.tap(178, 186)  # Back, or Stop if the temperature was steady and the shot ran
        self.m.send({"tp": "req:process:deactivate"})
