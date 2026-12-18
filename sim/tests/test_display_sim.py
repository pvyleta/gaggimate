"""Black-box tests of the display firmware in the simulator, over HTTP and /ws as the web UI talks to it.

The mock controller runs on the PC's clock, so the tests check what happens and plausible ranges, never exact
readings. Each test leaves the simulator in Standby with no process (the `sim` fixture) and removes what it created.
"""

import gzip
import json
import os
import re
import socket
import struct
import time
import uuid

from sim_client import MODES, parse_index, parse_shot, process_active

# The mock controller heats in a few seconds and the Default profile runs about 28 s; both are generous for a busy PC.
HEAT_TIMEOUT_S = 60
BREW_TIMEOUT_S = 120


def brew_mode(sim):
    """Brew mode; returns the profile's temperature once the status shows it."""
    sim.set_mode("brew")
    return sim.wait_until(lambda s: s["tt"] > 80, 10, "brew mode sets the profile's temperature")["tt"]


def heat_for_brew(sim):
    target = brew_mode(sim)
    sim.wait_until(lambda s: s["ct"] >= target - 2, HEAT_TIMEOUT_S, "heat to the brew temperature")
    return target


def profiles(sim):
    return sim.request("req:profiles:list").get("profiles") or []


def select_default_profile(sim):
    default = [p for p in profiles(sim) if p.get("label") == "Default"]
    assert default, "no Default profile"
    select_profile(sim, default[0]["id"])
    return default[0]


def select_profile(sim, profile_id):
    reply = sim.request("req:profiles:select", id=profile_id)
    assert not reply.get("error"), reply
    sim.wait_until(lambda s: s.get("puid") == profile_id, 10, "the selected profile shows in the status")


def start_brew(sim):
    sim.send({"tp": "req:process:activate", "ignoreWarnings": True})
    return sim.wait_until(process_active, 10, "the brew starts")


def recent_shot_ids(sim):
    code, body = sim.http("GET", "/api/history/recent.bin?limit=20")
    if code == 404:
        return []  # no history yet
    assert code == 200
    return parse_index(body)


# --- web server -------------------------------------------------------------------------------------------------------


def test_web_ui_and_its_assets_are_served(sim):
    code, body = sim.http("GET", "/")
    assert code == 200
    if body[:2] == b"\x1f\x8b":
        body = gzip.decompress(body)
    page = body.decode("utf-8", errors="replace")
    assert "<html" in page.lower()
    assets = re.findall(r'(?:src|href)="(/[^"]+\.(?:js|css))"', page)
    assert assets, "the page names no scripts or style sheets"
    for asset in assets:
        code, body = sim.http("GET", asset)
        assert code == 200 and body, asset


def test_status_endpoint(sim):
    status = sim.get_json("/api/status")
    assert {"mode", "tt", "ct"} <= status.keys()
    assert status["mode"] == MODES["standby"]


def test_settings_endpoint(sim):
    assert {"targetSteamTemp", "targetWaterTemp", "wifiSsid"} <= sim.get_json("/api/settings").keys()


def test_a_client_that_resets_while_being_written_to_leaves_the_server_running(sim, sim_host):
    host, port = sim_host.rsplit(":", 1)
    sock = socket.socket()
    # A small receive window, which the replies below fill, so that the server is still writing at the reset.
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
    sock.settimeout(5)
    sock.connect((host, int(port)))
    try:
        sock.sendall(b"GET /ws HTTP/1.1\r\nHost: sim\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     b"Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n")
        reply = b""
        while b"\r\n\r\n" not in reply:
            reply += sock.recv(1)
        assert b" 101 " in reply.split(b"\r\n")[0]
        request = json.dumps({"tp": "req:profiles:list", "rid": "reset"}).encode()
        key = os.urandom(4)  # a client masks its frames (RFC 6455)
        frame = bytes([0x81, 0x80 | len(request)]) + key + bytes(b ^ key[i % 4] for i, b in enumerate(request))
        sock.sendall(frame * 200)
        time.sleep(1)
    finally:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        sock.close()  # a reset, with replies still to send
    time.sleep(1)
    assert sim.http("GET", "/api/status")[0] == 200


# --- modes and heating ------------------------------------------------------------------------------------------------


def test_every_mode_shows_in_the_status(sim):
    for name in ("brew", "steam", "water", "standby"):
        assert sim.set_mode(name)["m"] == MODES[name]


def test_brew_mode_heats_to_the_profile_temperature(sim):
    target = heat_for_brew(sim)
    assert abs(sim.full_status()["ct"] - target) < 5


def test_standby_drops_the_target_temperature(sim):
    heat_for_brew(sim)
    sim.set_mode("standby")
    sim.wait_until(lambda s: s["tt"] == 0, 10, "standby turns the heater's target off")


def test_raise_and_lower_the_brew_temperature(sim):
    before = brew_mode(sim)
    sim.send({"tp": "req:raise-temp"})
    try:
        sim.wait_until(lambda s: s["tt"] == before + 1, 10, "raise-temp adds 1 C")
    finally:
        sim.send({"tp": "req:lower-temp"})
    sim.wait_until(lambda s: s["tt"] == before, 10, "lower-temp takes it off again")


# --- brewing ----------------------------------------------------------------------------------------------------------


def test_a_brew_runs_the_profile_to_its_end_and_saves_the_shot(sim):
    profile = select_default_profile(sim)
    target = heat_for_brew(sim)
    before = set(recent_shot_ids(sim))

    sim.events.clear()
    status = start_brew(sim)
    assert status["process"].get("s") == "brew"
    started = time.monotonic()
    sim.wait_until(lambda s: s["pr"] > 3, 30, "the pump builds pressure")
    status = sim.wait_until(lambda s: not process_active(s), BREW_TIMEOUT_S, "the brew ends by itself")
    assert (status.get("process") or {}).get("l") == "Finished", status
    assert time.monotonic() - started > 15

    shot_id = int(sim.wait_for_event("evt:history-shot-saved", 30)["id"])
    assert shot_id not in before
    assert shot_id in recent_shot_ids(sim)

    code, body = sim.http("GET", f"/api/history/{shot_id:06d}.slog")
    assert code == 200
    header, samples = parse_shot(body)
    assert header["profile_id"] == profile["id"]
    assert header["complete"], header
    assert header["duration_s"] > 15
    assert len(samples) > 50
    peak = max(s["pressure"] for s in samples)
    assert 6 <= peak <= 12.5, f"peak pressure {peak}"
    assert abs(sum(s["temp"] for s in samples) / len(samples) - target) < 5


def test_a_brew_stopped_early_ends_at_once(sim):
    select_default_profile(sim)
    heat_for_brew(sim)
    start_brew(sim)
    sim.pump(3)
    sim.send({"tp": "req:process:deactivate"})
    status = sim.wait_until(lambda s: not process_active(s), 5, "the brew stops when asked")
    assert (status.get("process") or {}).get("l") != "Finished"
    sim.send({"tp": "req:process:clear"})
    sim.wait_until(lambda s: s["pw"] == 0, 10, "the pump goes off")


def test_standby_ends_a_running_brew(sim):
    select_default_profile(sim)
    heat_for_brew(sim)
    start_brew(sim)
    sim.pump(2)
    sim.set_mode("standby")
    sim.wait_until(lambda s: s["pw"] == 0, 10, "the pump goes off in standby")


def test_a_flush_runs_and_stops(sim):
    brew_mode(sim)
    sim.send({"tp": "req:flush:start"})
    status = sim.wait_until(process_active, 10, "the flush starts")
    assert status["process"].get("u"), status
    sim.send({"tp": "req:process:deactivate"})
    sim.wait_until(lambda s: not process_active(s), 10, "the flush stops")


# --- profiles and settings --------------------------------------------------------------------------------------------


def test_save_select_and_delete_a_profile(sim):
    default = select_default_profile(sim)
    loaded = sim.request("req:profiles:load", id=default["id"]).get("profile")
    assert isinstance(loaded, dict)
    copy = {k: v for k, v in loaded.items() if k not in ("id", "selected", "favorite")}
    copy["label"] = label = f"sim-test {uuid.uuid4().hex[:6]}"

    saved = sim.request("req:profiles:save", profile=copy)
    assert not saved.get("error"), saved
    new_id = (saved.get("profile") or {}).get("id")
    assert new_id, saved
    try:
        assert new_id in [p["id"] for p in profiles(sim)]
        back = sim.request("req:profiles:load", id=new_id).get("profile")
        assert back["label"] == label
        assert back.get("phases") == loaded.get("phases")
        select_profile(sim, new_id)
        assert sim.full_status()["p"] == label
    finally:
        select_profile(sim, default["id"])
        reply = sim.request("req:profiles:delete", id=new_id)
    assert not reply.get("error"), reply
    assert new_id not in [p["id"] for p in profiles(sim)]


def test_the_utility_profiles_are_there(sim):
    assert {"flush", "descale"} <= {p["id"] for p in profiles(sim)}


def test_a_setting_survives_a_round_trip(sim):
    before = sim.get_json("/api/settings")["targetSteamTemp"]
    changed = before - 1 if before > 130 else before + 1
    try:
        code, body = sim.http("POST", "/api/settings", form={"targetSteamTemp": changed})
        assert code == 200, body[:200]
        assert sim.get_json("/api/settings")["targetSteamTemp"] == changed
    finally:
        sim.http("POST", "/api/settings", form={"targetSteamTemp": before})
    assert sim.get_json("/api/settings")["targetSteamTemp"] == before


# --- machine profiles -------------------------------------------------------------------------------------------------


def custom_machine_profile(sim, **extra):
    """A copy of the first built-in machine profile under a new id."""
    listed = sim.get_json("/api/machine-profiles")
    assert listed, "no machine profiles at all"
    profile = sim.get_json(f"/api/machine-profiles?id={listed[0]['id']}")
    profile.update(id=f"sim-test-{uuid.uuid4().hex[:6]}", name="Sim test", revision=1, **extra)
    return profile


def save_machine_profile(sim, profile):
    return sim.http("POST", "/api/machine-profiles", form={"profile": json.dumps(profile)})


def test_save_load_and_delete_a_machine_profile(sim):
    profile = custom_machine_profile(sim)
    code, body = save_machine_profile(sim, profile)
    assert code == 200, body[:300]
    try:
        back = sim.get_json(f"/api/machine-profiles?id={profile['id']}")
        assert back["name"] == "Sim test"
        assert back["settings"] == profile["settings"]
    finally:
        sim.http("DELETE", f"/api/machine-profiles?id={profile['id']}")
    assert sim.http("GET", f"/api/machine-profiles?id={profile['id']}")[0] == 404


def test_an_unknown_machine_profile_property_is_refused(sim):
    profile = custom_machine_profile(sim, noSuchProperty=1)
    code, body = save_machine_profile(sim, profile)
    if code == 200:
        sim.http("DELETE", f"/api/machine-profiles?id={profile['id']}")
    assert code == 400, body[:300]


# --- the simulator's own endpoints (sim/README.md) --------------------------------------------------------------------


def test_the_screen_can_be_captured(sim):
    code, body = sim.http("POST", "/sim/screenshot")
    assert code == 200
    assert body[:2] == b"BM"
    width, height = struct.unpack_from("<ii", body, 18)
    assert (width, abs(height)) == (480, 480)


def test_a_tap_on_the_standby_screen_wakes_into_brew_mode(sim):
    # A fresh simulator shows the first-run welcome screen in every mode until setup is done.
    before = sim.get_json("/api/settings").get("setupDone")
    try:
        assert sim.http("POST", "/api/settings", form={"setupDone": "true"})[0] == 200
        sim.pump(1)  # let the standby screen replace the welcome screen
        assert sim.http("POST", "/sim/tap?x=240&y=240")[0] == 200
        sim.wait_until(lambda s: s["m"] == MODES["brew"], 10, "the tap wakes the machine")
    finally:
        if not before:
            sim.http("POST", "/api/settings", form={"setupDone": "false"})


def test_the_brew_button_wakes_into_brew_mode(sim):
    try:
        assert sim.http("POST", "/sim/button?index=0&pressed=1")[0] == 200
        sim.wait_until(lambda s: s["m"] == MODES["brew"], 10, "the brew button selects brew mode")
    finally:
        sim.http("POST", "/sim/button?index=0&pressed=0")


def test_a_controller_error_stops_the_machine_until_cleared(sim):
    brew_mode(sim)
    try:
        assert sim.http("POST", "/sim/controller/error?code=4")[0] == 200
        status = sim.wait_until(lambda s: s["sys"]["s"] == "error", 10, "the error shows as the system state")
        assert status["m"] == MODES["standby"]
    finally:
        sim.http("POST", "/sim/controller/error?code=0")
    sim.wait_until(lambda s: s["sys"]["s"] == "ready", 10, "error code 0 clears it")


def test_the_link_comes_back_after_a_controller_restart(sim):
    brew_mode(sim)
    assert sim.http("POST", "/sim/controller/restart?down=1000")[0] == 200
    sim.wait_until(lambda s: s["lnk"] == "none", 5, "the link drops")
    assert sim.full_status()["m"] == MODES["standby"]
    sim.wait_until(lambda s: s["lnk"] != "none" and s["sys"]["s"] == "ready", 10, "the link comes back")
