"""Host tests for gm.py: decoders, conditions, shot files, redaction and the WebSocket request logic.

Run: python -m unittest discover -s fork/scripts/bench -p "test_*.py"
No machine needed; the WebSocket is replaced by a fake.
"""
import argparse
import contextlib
import io
import json
import os
import struct
import sys
import tempfile
import time
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gm  # noqa: E402


STATE = {"tp": "evt:status", "m": 1, "p": "Classic", "puid": "abc", "sa": False,
         "sys": {"s": "ready", "m": "", "c": 0},
         "warn": [{"k": "water", "l": 2, "a": True}, {"k": "flush", "l": 0, "a": True},
                  {"k": "descaling", "l": 1, "a": False}],
         "newKey": 7}
TELEMETRY = {"tp": "evt:status", "ct": 92.5, "tt": 93, "pr": 0.1, "fl": 0.0, "pw": 0, "hp": 12.5, "lnk": "uart",
             "process": None}


class StatusTests(unittest.TestCase):
    def test_decode_names_and_unknown_keys(self):
        status = gm.decode_status({**STATE, **TELEMETRY})
        self.assertEqual(status["mode"], "brew")
        self.assertEqual(status["state"], "ready")
        self.assertEqual(status["temp"], 92.5)
        self.assertEqual(status["profile_id"], "abc")
        self.assertIsNone(status["process"])
        self.assertEqual(status["other"], {"newKey": 7})

    def test_only_shown_warnings(self):
        self.assertEqual(gm.decode_status(STATE)["warnings"], ["water"])

    def test_process(self):
        status = gm.decode_status({"process": {"a": 1, "s": "brew", "l": "Extraction", "e": 12000, "u": 0}})
        self.assertEqual(status["process"], {"active": True, "stage": "brew", "phase": "Extraction",
                                             "elapsed_ms": 12000, "utility": False})

    def test_summary_drops_capabilities(self):
        summary = gm.summarize_status(gm.decode_status({**STATE, **TELEMETRY, "cp": True}))
        self.assertNotIn("has_pressure_sensor", summary)
        self.assertIn("temp", summary)

    def test_summary_drops_steam_boiler_on_single_boiler(self):
        single = gm.summarize_status(gm.decode_status({**TELEMETRY, "db": False, "cst": 0, "sa": False}))
        self.assertNotIn("steam_temp", single)
        self.assertNotIn("steam_heater_active", single)
        dual = gm.summarize_status(gm.decode_status({**TELEMETRY, "db": True, "cst": 120.5}))
        self.assertEqual(dual["steam_temp"], 120.5)

    def test_line_hides_an_idle_process(self):
        self.assertNotIn("[", gm.line_for(gm.decode_status({**TELEMETRY, "process": {"a": 0}})))
        line = gm.line_for(gm.decode_status({**TELEMETRY, "process": {"a": 1, "s": "brew", "l": "Brew", "e": 5000}}))
        self.assertIn("[brew Brew running 5.0s]", line)

    def test_line_with_partial_status(self):
        self.assertIn("standby/?", gm.line_for({"mode": "standby"}))
        line = gm.line_for(gm.decode_status({**STATE, **TELEMETRY}))
        self.assertIn("T=92.5/93C", line)
        self.assertIn("warn=water", line)


class ConditionTests(unittest.TestCase):
    status = gm.decode_status({**STATE, **TELEMETRY, "process": {"a": 0}})

    def check(self, text):
        return gm.check_condition(self.status, gm.parse_condition(text))

    def test_numbers(self):
        self.assertTrue(self.check("temp>=92"))
        self.assertTrue(self.check("temp < 93"))
        self.assertFalse(self.check("temp>92.5"))
        self.assertTrue(self.check("target_temp==93"))

    def test_strings_and_bools(self):
        self.assertTrue(self.check("state==ready"))
        self.assertTrue(self.check("mode=BREW"))
        self.assertTrue(self.check("mode!=steam"))
        self.assertTrue(self.check("process.active==false"))
        self.assertTrue(self.check("steam_heater_active==false"))

    def test_missing_field_is_not_met(self):
        self.assertFalse(self.check("nothing>1"))
        self.assertTrue(self.check("nothing==null"))
        self.assertFalse(self.check("state>1"))

    def test_bad_syntax(self):
        with self.assertRaises(gm.GmError):
            gm.parse_condition("temp about 92")

    def test_parse_splits_field_operator_and_value(self):
        for text, parsed in (
            ("temp>=92", ("temp", ">=", "92")),
            ("\ttemp <\t93 \n", ("temp", "<", "93")),
            ("mode=BREW", ("mode", "==", "BREW")),
            ("a.b.c!=x", ("a.b.c", "!=", "x")),
            ("a===b", ("a", "==", "=b")),
            ("a<>b", ("a", "<", ">b")),
            ("name==two words", ("name", "==", "two words")),
            ("a=", ("a", "==", "")),
            ("a=\nb", ("a", "==", "b")),
        ):
            with self.subTest(text=text):
                self.assertEqual(gm.parse_condition(text), parsed)

    def test_parse_rejects(self):
        for text in ("", "=5", "1a=5", "a b=1", "temp", "a=b\nc"):
            with self.subTest(text=text), self.assertRaises(gm.GmError):
                gm.parse_condition(text)

    def test_parse_long_space_runs(self):
        # The value pattern this parser replaced took quadratic time on these.
        spaces = " " * 20000
        self.assertEqual(gm.parse_condition("a=b" + spaces + "c"), ("a", "==", "b" + spaces + "c"))
        with self.assertRaises(gm.GmError):
            gm.parse_condition("a=b" + spaces + "c\nd")


def index_bytes(entries):
    header = struct.pack("<IHHII", gm.INDEX_MAGIC, 1, gm.INDEX_ENTRY_SIZE, len(entries), 99) + bytes(gm.INDEX_HEADER_SIZE - 16)
    body = b""
    for shot_id, flags, name in entries:
        entry = struct.pack("<IIIHBB", shot_id, 1765000000, 28500, 361, 4, flags)
        entry += b"id-" + str(shot_id).encode() + bytes(32 - 3 - len(str(shot_id)))
        entry += name.encode() + bytes(48 - len(name.encode()))
        entry += struct.pack("<HHH", 931, 92, 180)
        body += entry + bytes(gm.INDEX_ENTRY_SIZE - len(entry))
    return header + body


class IndexTests(unittest.TestCase):
    def test_entries(self):
        data = index_bytes([(12, gm.SHOT_FLAG_COMPLETED | gm.SHOT_FLAG_HAS_NOTES, "Café"),
                            (11, gm.SHOT_FLAG_DELETED, "Old")])
        entries = gm.parse_index(data)
        self.assertEqual(len(entries), 1)
        e = entries[0]
        self.assertEqual((e["id"], e["profile"], e["profile_id"]), (12, "Café", "id-12"))
        self.assertEqual((e["duration_s"], e["weight"], e["avg_temp"], e["max_pressure"], e["avg_flow"]),
                         (28.5, 36.1, 93.1, 9.2, 1.8))
        self.assertTrue(e["completed"] and e["has_notes"])
        self.assertEqual(len(gm.parse_index(data, include_deleted=True)), 2)

    def test_bad_magic(self):
        with self.assertRaises(gm.GmError):
            gm.parse_index(bytes(64))


def shot_bytes(version=7, samples=((0, 925, 10, 150, 0), (250, 930, 85, 210, 12), (500, 931, 90, 200, 361)),
               transitions=((0, 0, 5, "Preinfusion"), (2, 1, 1, "Extraction")), sample_count=None):
    """A shot file with tick, current temp, current pressure, pump flow and weight (mask bits 0, 2, 4, 5, 9)."""
    mask = (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 9)
    elapsed = version >= 6
    sample_size = 4 * 2 + (4 if elapsed else 2)
    header = bytearray(gm.SHOT_HEADER_V5 if version >= 5 else gm.SHOT_HEADER_V4)
    struct.pack_into("<IBBH", header, 0, gm.SHOT_MAGIC, version, sample_size, len(header))
    struct.pack_into("<H", header, 8, 250)
    count = len(samples) if sample_count is None else sample_count
    struct.pack_into("<IIII", header, 12, mask, count, 500, 1765000000)
    header[28:28 + 5] = b"prof1"
    header[60:60 + 7] = b"Classic"
    struct.pack_into("<H", header, 108, 361)
    if version >= 5:
        for i, (index, phase, reason, name) in enumerate(transitions):
            offset = gm.TRANSITIONS_OFFSET + i * gm.TRANSITION_SIZE
            struct.pack_into("<HBB", header, offset, index, phase, reason)
            header[offset + 4:offset + 4 + len(name)] = name.encode()
        tail = gm.TRANSITIONS_OFFSET + gm.MAX_TRANSITIONS * gm.TRANSITION_SIZE
        struct.pack_into("<BBH", header, tail, len(transitions), 1, 120)
    body = b""
    for t, ct, cp, fl, v in samples:
        body += struct.pack("<I" if elapsed else "<H", t if elapsed else t // 250)
        body += struct.pack("<HHhH", ct, cp, fl, v)
    return bytes(header) + body


class ShotTests(unittest.TestCase):
    def test_v7(self):
        header, samples = gm.parse_shot(shot_bytes())
        self.assertEqual((header["profile"], header["profile_id"], header["samples"]), ("Classic", "prof1", 3))
        self.assertEqual((header["duration_s"], header["weight"], header["exit_reason"]), (0.5, 36.1, "volumetric target"))
        self.assertFalse(header["incomplete"])
        self.assertEqual([p["name"] for p in header["phases"]], ["Preinfusion", "Extraction"])
        self.assertEqual(samples[1], {"time_ms": 250, "temp": 93.0, "pressure": 8.5, "pump_flow": 2.1,
                                      "weight": 1.2, "phase": "Preinfusion"})
        self.assertEqual(samples[2]["phase"], "Extraction")
        stats = gm.shot_stats(samples)
        self.assertEqual(stats["pressure"]["max"], 9.0)

    def test_v4_ticks(self):
        header, samples = gm.parse_shot(shot_bytes(version=4))
        self.assertEqual([s["time_ms"] for s in samples], [0, 250, 500])
        self.assertEqual(header["phases"], [])

    def test_unfinished_file(self):
        header, samples = gm.parse_shot(shot_bytes(sample_count=0)[:-3])
        self.assertTrue(header["incomplete"])
        self.assertEqual(len(samples), 2)

    def test_wrong_sample_size(self):
        data = bytearray(shot_bytes())
        data[5] = 99
        with self.assertRaises(gm.GmError):
            gm.parse_shot(bytes(data))


class SettingsTests(unittest.TestCase):
    def test_redact(self):
        settings = {"wifiSsid": "net", "wifiPassword": "secret", "apPassword": "", "haPassword": "x",
                    "nested": {"tokenValue": "t"}, "pid": "1,2,3"}
        out = gm.redact(settings)
        self.assertEqual(out["wifiPassword"], gm.REDACTED)
        self.assertEqual(out["apPassword"], "")
        self.assertEqual(out["nested"]["tokenValue"], gm.REDACTED)
        self.assertEqual((out["wifiSsid"], out["pid"]), ("net", "1,2,3"))
        self.assertEqual(gm.redact(settings, show_secrets=True), settings)

    def test_redact_hides_both_sides_of_a_secret_comparison(self):
        changes = {"wifiPassword": {"before": "old-secret", "after": "new-secret"},
                   "targetSteamTemp": {"before": "140", "after": "145"},
                   "apPassword": {"before": "", "after": "---unchanged---"}}
        out = gm.redact(changes)
        self.assertEqual(out["wifiPassword"], {"before": gm.REDACTED, "after": gm.REDACTED})
        self.assertEqual(out["targetSteamTemp"], {"before": "140", "after": "145"})
        self.assertEqual(out["apPassword"], {"before": "", "after": "---unchanged---"})
        self.assertEqual(gm.redact(changes, show_secrets=True), changes)

    def test_set_prints_no_password(self):
        settings = {"wifiPassword": "old-secret", "targetSteamTemp": 140}

        class FakeMachine(gm.Machine):
            def http_json(self, method, path, form=None):
                return dict(settings)

            def http(self, method, path, form=None, timeout=None):
                settings.update(form)
                return 200, {}, b"{}"

        args = argparse.Namespace(assignments=["wifiPassword=new-secret", "targetSteamTemp=145"], force=False,
                                  show_secrets=False)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(gm.cmd_set(FakeMachine("test.invalid"), args), gm.EXIT_OK)
        self.assertNotIn("secret", out.getvalue())
        self.assertEqual(json.loads(out.getvalue())["targetSteamTemp"], {"before": 140, "after": "145"})

    def test_assignments(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "pw.txt")
            with open(path, "w", encoding="utf-8") as f:
                f.write("hunter2\n")
            fields = gm.parse_assignments(["targetSteamTemp=145", f"wifiPassword=@{path}", "pid=1=2"])
        self.assertEqual(fields, {"targetSteamTemp": "145", "wifiPassword": "hunter2", "pid": "1=2"})
        with self.assertRaises(gm.GmError):
            gm.parse_assignments(["novalue"])


class PathTests(unittest.TestCase):
    def test_paths(self):
        self.assertEqual(gm.request_path("api/status"), "/api/status")
        self.assertEqual(gm.request_path("/api/status"), "/api/status")
        with self.assertRaises(gm.GmError):
            gm.request_path("C:/Program Files/Git/api/status")
        with self.assertRaises(gm.GmError):
            gm.request_path(r"C:\Program Files\Git\api\status")

    def test_refused_path_is_not_unreachable(self):
        # http.client refuses the space before it opens a connection, so no machine is needed.
        m = gm.Machine("test.invalid")
        m._address = "127.0.0.1"
        with self.assertRaises(gm.GmError) as caught:
            m.http("GET", "/api/bad path")
        self.assertEqual(caught.exception.status, gm.EXIT_FAIL)
        self.assertIn("bad request path", str(caught.exception))


class FakeSocket:
    """Stands in for websocket-client: queued messages come back from recv; replies are produced by a callback.

    With nothing queued, recv waits out its timeout as the real one does: gm.py's loops count on that not to spin."""

    timeout = 0.0

    def __init__(self, messages=(), on_send=None):
        self.queue = [json.dumps(m) for m in messages]
        self.sent = []
        self.on_send = on_send

    def settimeout(self, timeout):
        self.timeout = timeout

    def send(self, text):
        message = json.loads(text)
        self.sent.append(message)
        if self.on_send:
            self.queue.extend(json.dumps(m) for m in self.on_send(message))

    def recv(self):
        import websocket

        if not self.queue:
            time.sleep(self.timeout)
            raise websocket.WebSocketTimeoutException("timed out")
        return self.queue.pop(0)

    def close(self):
        pass


def machine_with(socket):
    m = gm.Machine("test.invalid", timeout=0.3)
    m._ws = socket
    return m


OLD, NEW = "v1.10.0-mateuino1", "v1.10.0-g1a2b3c4"


class FakeModule(gm.Machine):
    """A module as `update` sees it: versions, modes, progress events and a restart that applies the startup mode.

    `owner` is what a person does, as the modes they choose, at the moment named by `when`:
    "downloading" (the install request), "startup" (right after the module applied its startup mode),
    "restarting" (between two looks of gm.py, while the controller is not updated yet) or "settling" (the last look
    before the end). `cancels_startup` is their Standby while the module still holds its startup mode back: nothing
    shows, but the module drops the switch.
    """

    def __init__(self, mode=0, install_by_tag=True, install="ok", process=None, offered=False, startup=1, owner=(),
                 when="settling", cancels_startup=False):
        super().__init__("test.invalid", timeout=0.2)
        self.startup, self.owner, self.when, self.cancels_startup = startup, list(owner), when, cancels_startup
        self.restarts_seen = 0
        self.mode, self.install, self.install_by_tag, self.process = mode, install, install_by_tag, process
        self.display = self.controller = OLD
        self.offered, self.latest = offered, "1.10.0-mateuino2"
        self.channel = "latest"
        self.stamps = {"nightly": "v1.10.0-12-g7654321"}
        self.pending = None
        self.asked_since_restart = None
        self.sock = FakeSocket(on_send=self.answer)
        self._ws = self.sock
        self.sock.queue = [json.dumps(m) for m in self.status_messages()]

    def status_messages(self):
        return [{**STATE, "m": self.mode}, {**TELEMETRY, "process": self.process}]

    def owner_acts(self, moment):
        """The status messages that the person's presses bring, if this is their moment."""
        if moment != self.when:
            return []
        messages = []
        for mode in self.owner:
            self.mode = mode
            messages += self.status_messages()
        self.owner = []
        return messages

    def http_json(self, method, path, form=None):
        return {"startupMode": "brew" if self.startup == 1 else "standby", "wifiPassword": "secret"}

    def ota_settings(self):
        info = {"tp": "res:ota-settings", "displayVersion": self.display, "controllerVersion": self.controller,
                "channel": self.channel, "latestVersion": self.latest, "displayUpdateAvailable": self.offered}
        if self.install_by_tag:
            info["installTag"] = True
        return info

    def answer(self, message):
        if message["tp"] == "req:ota-settings":
            before = []
            if self.asked_since_restart is not None:
                self.asked_since_restart += 1
                if self.install == "reverts_in_trial" and self.asked_since_restart > 1:
                    self.controller = OLD
                if self.asked_since_restart == 2:
                    before = self.owner_acts("settling")
            elif message.get("update"):
                before = self.owner_acts("checking")
            answer = self.ota_settings()
            # What the person does reaches gm.py after this answer: only listening on the same connection hears it.
            after = self.owner_acts("restarting") if self.asked_since_restart == 1 else []
            return [*before, answer, *after]
        if message["tp"] == "req:change-mode":
            self.mode = message["mode"]
            return self.status_messages()
        if message["tp"] == "req:ota-start":
            pressed = self.owner_acts("downloading")
            if self.install == "failed":
                return [*pressed, {"tp": "evt:ota-progress", "phase": 5, "progress": 0}]
            if self.install == "taken_over":
                self.mode, self.process = 1, {"a": 1, "s": "brew"}
                refusal = {"tp": "evt:ota-refused", "tag": message.get("tag"), "rid": message["rid"], "reason": "not idle"}
                return [*self.status_messages(), refusal]
            if self.install == "refused":
                # Like the module: a refusal names the tag it was asked for, or else the component.
                named = {"tag": message["tag"]} if message.get("tag") else {"cp": message.get("cp")}
                return [{"tp": "evt:ota-refused", **named, "rid": message["rid"], "reason": "not idle"}]
            # A build reports its version, which for a tag such as "nightly" is not the tag.
            self.pending = self.stamps.get(message.get("tag"), message.get("tag")) or "v" + self.latest
            if self.install == "newer_than_offered":
                self.pending = "v1.10.0-mateuino3"
            if self.install == "other_refused":
                # A second client asked for the same tag while this install runs.
                return [{"tp": "evt:ota-refused", "tag": message.get("tag"), "rid": "someone-else", "reason": "busy"},
                        {"tp": "evt:ota-progress", "phase": 4, "progress": 0}]
            return [{"tp": "evt:ota-progress", "phase": 1, "progress": 50},
                    {"tp": "evt:ota-progress", "phase": 4, "progress": 0}]
        return []

    def pump(self, seconds):
        if self.pending:
            raise gm.GmError("lost the WebSocket")  # the module restarts once the install is done
        super().pump(seconds)

    def reset(self):
        # The restart: the new build comes up, brings the controller along, then applies the startup mode.
        self.raw_status, self.events = {}, []
        if self.pending:
            self.display = self.pending
            self.controller = OLD if self.install in ("controller_reverted", "slow_controller") else self.pending
            self.pending = None
            self.mode = 0 if self.cancels_startup else self.startup
            self.asked_since_restart = 0
            self.sock.queue = [json.dumps(m) for m in self.status_messages() + self.owner_acts("startup")]
            return
        if self.install == "slow_controller" and self.asked_since_restart:
            self.controller = self.display
            self.asked_since_restart = 0
        self.sock.queue = [json.dumps(m) for m in self.status_messages()]

    def sent(self, tp):
        # Without the request id, which differs every time.
        return [{k: v for k, v in m.items() if k != "rid"} for m in self.sock.sent if m["tp"] == tp]


class FakeClock:
    """A clock that only a sleep moves, so that waiting costs no real time."""

    def __init__(self):
        self.now = 0.0

    def monotonic(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


class UpdateTests(unittest.TestCase):
    def run_update(self, module, *argv):
        args = gm.build_parser().parse_args(["update", *argv, "--settle", "0.2", "--wait", "1",
                                             "--check-timeout", "0.3", "--start-timeout", "0.3"])
        out = io.StringIO()
        self.err = io.StringIO()
        clock = FakeClock()
        with mock.patch.object(gm.time, "sleep", clock.sleep), mock.patch.object(gm.time, "monotonic", clock.monotonic), \
                mock.patch.object(gm, "UPDATE_POLL_S", 0.05), \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(self.err):
            status = args.run(module, args)
        return status, json.loads(out.getvalue())

    def test_without_a_tag_it_only_reports(self):
        module = FakeModule()
        _status, report = self.run_update(module)
        self.assertEqual((report["module"], report["installs_by_tag"]), (OLD, True))
        self.assertEqual(module.sent("req:ota-start"), [])
        self.assertEqual(module.sent("req:change-mode"), [])

    def test_install_by_tag_ends_in_the_mode_it_found(self):
        module = FakeModule(mode=0)
        status, report = self.run_update(module, NEW)
        self.assertEqual(status, gm.EXIT_OK)
        self.assertEqual(module.sent("req:ota-start"), [{"tp": "req:ota-start", "cp": "display", "tag": NEW}])
        self.assertEqual((report["module"], report["controller"], report["mode"]), (NEW, NEW, "standby"))
        self.assertEqual(module.mode, 0)  # the restart's Brew was undone

    def test_a_brewing_temperature_machine_goes_back_to_brew(self):
        module = FakeModule(mode=1)
        _status, report = self.run_update(module, NEW)
        self.assertEqual(module.sent("req:change-mode")[0]["mode"], 0)  # Standby before the install
        self.assertEqual((module.mode, report["mode_before"]), (1, "brew"))

    def test_refuses_during_a_process(self):
        module = FakeModule(mode=1, process={"a": 1, "s": "brew"})
        with self.assertRaises(gm.GmError):
            self.run_update(module, NEW)
        self.assertEqual(module.sent("req:ota-start"), [])
        self.assertEqual(module.sent("req:change-mode"), [])

    def test_never_sends_a_tag_to_firmware_that_would_ignore_it(self):
        # Older firmware ignores "tag" and would install the latest release instead.
        module = FakeModule(install_by_tag=False)
        with self.assertRaises(gm.GmError):
            self.run_update(module, NEW)
        self.assertEqual(module.sent("req:ota-start"), [])

    def test_any_release_name_is_installed(self):
        for tag in ("v1.10.0", "v1.11.0-alpha1", "v1.11.0-rc.1"):
            with self.subTest(tag=tag):
                module = FakeModule()
                status, report = self.run_update(module, tag)
                self.assertEqual((status, report["module"], report["controller"]), (gm.EXIT_OK, tag, tag))

    def test_a_tag_that_is_no_version_waits_for_whatever_the_build_reports(self):
        module = FakeModule()
        status, report = self.run_update(module, "nightly")
        self.assertEqual(module.sent("req:ota-start"), [{"tp": "req:ota-start", "cp": "display", "tag": "nightly"}])
        self.assertEqual((status, report["installed"]), (gm.EXIT_OK, "v1.10.0-12-g7654321"))

    def test_a_tag_that_is_no_version_can_be_installed_over_itself(self):
        module = FakeModule()
        module.display = module.controller = module.stamps["nightly"]
        status, report = self.run_update(module, "nightly")
        self.assertEqual((status, report["installed"], report["controller"]), (gm.EXIT_OK, module.stamps["nightly"],
                                                                            module.stamps["nightly"][:gm.CONTROLLER_VERSION_CHARS]))
        self.assertEqual(module.mode, 0)
        self.assertFalse(report["changed"])
        self.assertIn("rollback", report["note"])  # the version cannot tell a reinstall from a rollback

    def test_refuses_a_tag_that_would_leave_the_download_url(self):
        for tag in ("v1.10.0-g1a2b3c4/x", "..", "v1.10.0?x=1", "v1.10.0 ", "_v1.10.0", "v" + "1" * 32):
            module = FakeModule()
            with self.assertRaises(gm.GmError):
                self.run_update(module, tag)
            self.assertEqual(module.sent("req:ota-start"), [])

    def test_a_refused_install_restores_the_mode(self):
        module = FakeModule(mode=1, install="refused")
        with self.assertRaises(gm.GmError):
            self.run_update(module, NEW)
        self.assertEqual(module.mode, 1)

    def test_a_refusal_names_the_tag_or_else_the_component(self):
        for argv, named in ((NEW, NEW), ("--latest", "the display update")):
            with self.subTest(argv=argv):
                module = FakeModule(install="refused", install_by_tag=argv == NEW, offered=True)
                with self.assertRaises(gm.GmError) as caught:
                    self.run_update(module, argv)
                self.assertIn(f"refused to install {named}: not idle", str(caught.exception))

    def test_leaves_a_machine_that_someone_else_has_taken_over(self):
        module = FakeModule(mode=1, install="taken_over")
        with self.assertRaises(gm.GmError):
            self.run_update(module, NEW)
        self.assertEqual(module.sent("req:change-mode"), [{"tp": "req:change-mode", "mode": 0}])  # only the first one

    def test_latest_looks_for_releases_whatever_channel_the_module_is_on(self):
        module = FakeModule(install_by_tag=False, offered=True)
        module.channel = "nightly"
        self.run_update(module, "--latest")
        looks = [m for m in module.sent("req:ota-settings") if m.get("update")]
        self.assertEqual([m["channel"] for m in looks], ["latest"])

    def test_a_failed_download_restores_the_mode(self):
        module = FakeModule(mode=1, install="failed")
        with self.assertRaises(gm.GmError):
            self.run_update(module, NEW)
        self.assertEqual(module.mode, 1)

    def test_another_clients_refusal_does_not_end_this_install(self):
        _status, report = self.run_update(FakeModule(install="other_refused"), NEW)
        self.assertEqual(report["installed"], NEW)

    def test_a_controller_that_goes_back_during_the_trial_is_not_a_success(self):
        module = FakeModule(mode=1, install="reverts_in_trial")
        with self.assertRaises(gm.GmError) as caught:
            self.run_update(module, NEW)
        self.assertIn("no longer runs", str(caught.exception))
        self.assertEqual(module.mode, 0)  # left in Standby

    def test_latest_reports_what_was_installed_not_what_was_first_offered(self):
        module = FakeModule(install_by_tag=False, offered=True, install="newer_than_offered")
        _status, report = self.run_update(module, "--latest")
        self.assertEqual((report["installed"], report["controller"]), ("v1.10.0-mateuino3", "v1.10.0-mateuino3"))

    def test_reports_a_controller_that_did_not_take_the_build(self):
        module = FakeModule(install="controller_reverted")
        with self.assertRaises(gm.GmError) as caught:
            self.run_update(module, NEW)
        self.assertIn(OLD, str(caught.exception))
        self.assertEqual(module.mode, 0)  # left in Standby

    def changes(self, module):
        """The modes that gm.py asked for, in order."""
        return [m["mode"] for m in module.sent("req:change-mode")]

    def test_an_untouched_machine_goes_back_to_brew_whatever_its_startup_mode(self):
        for startup, asked in ((1, [0, 0, 1]), (0, [0, 1])):
            module = FakeModule(mode=1, startup=startup)
            self.run_update(module, NEW)
            self.assertEqual((module.mode, self.changes(module)), (1, asked), f"startup mode {startup}")
            self.assertNotIn("leaving", self.err.getvalue())

    def test_a_standby_while_the_startup_mode_is_held_back_restores_nothing(self):
        module = FakeModule(mode=1, cancels_startup=True)
        _status, report = self.run_update(module, NEW)
        self.assertEqual((module.mode, report["mode"], self.changes(module)), (0, "standby", [0]))
        self.assertIn("did not switch to its startup mode", self.err.getvalue())

    def test_a_standby_that_beats_gm_to_the_startup_mode_restores_nothing(self):
        module = FakeModule(mode=1, owner=[0], when="startup")
        self.run_update(module, NEW)
        self.assertEqual((module.mode, self.changes(module)), (0, [0]))
        self.assertIn("before this command sent it there", self.err.getvalue())

    def test_a_standby_still_on_its_way_when_gm_undoes_the_startup_mode_restores_nothing(self):
        module = FakeModule(mode=1, owner=[0], when="restarting")
        self.run_update(module, NEW)
        self.assertEqual((module.mode, self.changes(module)), (0, [0]))
        self.assertIn("before this command sent it there", self.err.getvalue())

    def test_a_standby_chosen_later_restores_nothing(self):
        for startup in (0, 1):
            module = FakeModule(mode=1, startup=startup, owner=[1, 0])
            self.run_update(module, NEW)
            self.assertEqual(module.mode, 0, f"startup mode {startup}")
            self.assertNotIn(1, self.changes(module))
            self.assertIn("not switching back to brew", self.err.getvalue())

    def test_a_mode_chosen_during_the_update_is_not_overruled(self):
        for before, startup, chosen, asked in ((1, 0, 1, [0]), (0, 0, 1, []), (1, 1, 1, [0, 0]), (1, 0, 2, [0])):
            module = FakeModule(mode=before, startup=startup, owner=[chosen])
            _status, report = self.run_update(module, NEW)
            self.assertEqual((module.mode, self.changes(module)), (chosen, asked), (before, startup, chosen))
            self.assertEqual(report["installed"], NEW)
            self.assertIn("no longer holding Standby", self.err.getvalue())

    def test_a_change_made_between_two_looks_is_heard(self):
        module = FakeModule(mode=1, startup=0, install="slow_controller", owner=[1, 0], when="restarting")
        self.run_update(module, NEW)
        self.assertEqual((module.mode, self.changes(module)), (0, [0]))

    def test_a_failed_install_restores_nothing_after_someone_changed_the_mode(self):
        module = FakeModule(mode=1, install="failed", owner=[1, 0], when="downloading")
        with self.assertRaises(gm.GmError):
            self.run_update(module, NEW)
        self.assertEqual((module.mode, self.changes(module)), (0, [0]))

    def test_does_not_start_an_install_after_someone_changed_the_mode(self):
        module = FakeModule(mode=1, install_by_tag=False, offered=True, owner=[1, 0], when="checking")
        with self.assertRaises(gm.GmError):
            self.run_update(module, "--latest")
        self.assertEqual((module.mode, module.sent("req:ota-start"), self.changes(module)), (0, [], [0]))

    def test_nothing_to_do_when_both_boards_run_it(self):
        module = FakeModule()
        module.display = module.controller = NEW
        _status, report = self.run_update(module, NEW)
        self.assertFalse(report["changed"])
        self.assertEqual(module.sent("req:ota-start"), [])

    def test_a_controller_only_change_counts_as_changed(self):
        module = FakeModule()
        module.display = NEW  # the module already runs it; the controller runs the old build
        _status, report = self.run_update(module, NEW)
        self.assertEqual(len(module.sent("req:ota-start")), 1)
        self.assertEqual((report["module"], report["controller"], report["changed"]), (NEW, NEW, True))
        self.assertNotIn("note", report)

    def test_latest_installs_what_the_module_offers(self):
        module = FakeModule(install_by_tag=False, offered=True)
        _status, report = self.run_update(module, "--latest")
        self.assertEqual(module.sent("req:ota-start"), [{"tp": "req:ota-start", "cp": "display"}])
        self.assertEqual(report["installed"], "v1.10.0-mateuino2")

    def test_latest_with_nothing_offered(self):
        module = FakeModule(mode=1)
        with self.assertRaises(gm.GmError):
            self.run_update(module, "--latest")
        self.assertEqual(module.sent("req:ota-start"), [])
        self.assertEqual(module.mode, 1)


class HostTests(unittest.TestCase):
    def test_split_host(self):
        self.assertEqual(gm.split_host("gaggimate.local"), ("gaggimate.local", 80))
        self.assertEqual(gm.split_host("127.0.0.1:8080"), ("127.0.0.1", 8080))
        for bad in ("host:", ":8080", "host:http", "host:0", "host:65536", "::1"):
            with self.subTest(bad=bad), self.assertRaises(gm.GmError):
                gm.split_host(bad)

    def test_address_keeps_a_port_other_than_80(self):
        self.assertEqual(gm.Machine("127.0.0.1:8080").address(), "127.0.0.1:8080")
        self.assertEqual(gm.Machine("127.0.0.1:80").address(), "127.0.0.1")
        self.assertEqual(gm.Machine("127.0.0.1").address(), "127.0.0.1")


class MachineTests(unittest.TestCase):
    def test_status_waits_for_both_halves(self):
        m = machine_with(FakeSocket([STATE, {"tp": "evt:other"}, TELEMETRY]))
        status = m.status()
        self.assertEqual((status["mode"], status["temp"]), ("brew", 92.5))
        self.assertEqual(m.events, [{"tp": "evt:other"}])

    def test_status_times_out(self):
        with self.assertRaises(gm.GmError):
            machine_with(FakeSocket([STATE])).status()

    def test_request_matches_rid(self):
        def reply(message):
            return [{"tp": "res:profiles:load", "rid": "someone-else"},
                    {"tp": "res:profiles:load", "rid": message["rid"], "profile": {"id": message["id"]}}]

        m = machine_with(FakeSocket(on_send=reply))
        answer = m.request("req:profiles:load", {"id": "p1"})
        self.assertEqual(answer["profile"], {"id": "p1"})
        self.assertEqual(m.events, [{"tp": "res:profiles:load", "rid": "someone-else"}])

    def test_set_mode(self):
        def reply(message):
            return [{**STATE, "m": message["mode"]}] if message["tp"] == "req:change-mode" else []

        sock = FakeSocket([{**STATE, "m": 0}, TELEMETRY], on_send=reply)
        status = gm.set_mode(machine_with(sock), "steam")
        self.assertEqual(status["mode"], "steam")
        self.assertEqual(sock.sent, [{"tp": "req:change-mode", "mode": 2}])

    def test_set_mode_refuses_when_not_ready(self):
        sock = FakeSocket([{**STATE, "sys": {"s": "waiting_controller", "m": "Waiting", "c": 0}}, TELEMETRY])
        with self.assertRaises(gm.GmError):
            gm.set_mode(machine_with(sock), "brew")
        self.assertEqual(sock.sent, [])

    def test_wait_reports_not_met(self):
        m = machine_with(FakeSocket([STATE, TELEMETRY]))
        met, _status = m.wait_for([gm.parse_condition("temp>=100")], timeout=0.2)
        self.assertFalse(met)


RUNNING = {"tp": "evt:status", "process": {"a": 1, "s": "brew", "l": "Extraction", "e": 5000, "u": 0}}
FLUSHING = {"tp": "evt:status", "process": {"a": 1, "s": "brew", "l": "Flush", "e": 2000, "u": 1}}
IDLE = {"tp": "evt:status", "process": {"a": 0, "u": 1}}


def brew_args(**overrides):
    values = dict(action="start", profile=None, max_seconds=120, ignore_warnings=False, no_follow=False, quiet=True,
                  save_timeout=0.1)
    values.update(overrides)
    return argparse.Namespace(**values)


class ProcessTests(unittest.TestCase):
    def test_brew_start_refuses_a_running_process(self):
        sock = FakeSocket([{**STATE, "m": 1}, TELEMETRY, RUNNING])
        m = machine_with(sock)
        m.pump(0.1)
        with contextlib.redirect_stdout(io.StringIO()), self.assertRaises(gm.GmError) as caught:
            gm.cmd_brew(m, brew_args(max_seconds=0.5))
        self.assertIn("already running", str(caught.exception))
        self.assertEqual(sock.sent, [])

    def test_interrupt_while_the_brew_starts_stops_it(self):
        class InterruptingSocket(FakeSocket):
            activated = False

            def recv(self):
                if self.activated:
                    raise KeyboardInterrupt
                return super().recv()

        def on_send(message):
            if message["tp"] == "req:process:activate":
                sock.activated = True
            return []

        sock = InterruptingSocket([{**STATE, "m": 1}, TELEMETRY], on_send=on_send)
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(KeyboardInterrupt):
            gm.cmd_brew(machine_with(sock), brew_args())
        self.assertEqual([s["tp"] for s in sock.sent], ["req:process:activate", "req:process:deactivate"])

    def test_interrupt_after_the_brew_ended_stops_nothing(self):
        # Another client may start a process while gm.py waits for the shot record; a Ctrl+C then must not stop it.
        class EndingSocket(FakeSocket):
            def recv(self):
                if not self.queue and any(s["tp"] == "req:process:activate" for s in self.sent):
                    raise KeyboardInterrupt
                return super().recv()

        def on_send(message):
            if message["tp"] == "req:process:activate":
                return [RUNNING, {"tp": "evt:status", "process": {"a": 0, "u": 0}}]
            return []

        sock = EndingSocket([{**STATE, "m": 1}, TELEMETRY], on_send=on_send)
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(KeyboardInterrupt):
            gm.cmd_brew(machine_with(sock), brew_args(save_timeout=5))
        self.assertEqual([s["tp"] for s in sock.sent], ["req:process:activate"])

    def test_flush_stop_when_idle_sends_nothing(self):
        sock = FakeSocket([STATE, TELEMETRY, IDLE])
        m = machine_with(sock)
        m.pump(0.1)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(gm.cmd_flush(m, argparse.Namespace(action="stop")), gm.EXIT_OK)
        self.assertEqual(sock.sent, [])
        self.assertTrue(json.loads(out.getvalue())["success"])

    def test_flush_stop_releases_a_held_flush(self):
        def on_send(message):
            if message["tp"] == "req:flush:stop":
                return [{"tp": "res:flush:stop", "rid": message["rid"], "success": True}, IDLE]
            return []

        sock = FakeSocket([STATE, TELEMETRY, FLUSHING], on_send=on_send)
        m = machine_with(sock)
        m.pump(0.1)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(gm.cmd_flush(m, argparse.Namespace(action="stop")), gm.EXIT_OK)
        self.assertEqual([s["tp"] for s in sock.sent], ["req:flush:stop"])  # never a deactivate
        self.assertTrue(json.loads(out.getvalue())["success"])

    def test_flush_stop_leaves_a_brew_alone(self):
        sock = FakeSocket([STATE, TELEMETRY, RUNNING])
        m = machine_with(sock)
        m.pump(0.1)
        with self.assertRaises(gm.GmError):
            gm.cmd_flush(m, argparse.Namespace(action="stop"))
        self.assertEqual(sock.sent, [])

    def test_flush_stop_reports_a_process_that_runs_on(self):
        # A timed flush, a descale or a backflush: the release leaves it running, and gm.py says so rather than end it.
        def on_send(message):
            return [{"tp": "res:flush:stop", "rid": message["rid"], "success": True}] if "rid" in message else []

        sock = FakeSocket([STATE, TELEMETRY, FLUSHING], on_send=on_send)
        m = machine_with(sock)
        m.pump(0.1)
        err = io.StringIO()
        with mock.patch.object(gm, "FLUSH_STOP_WAIT_S", 0.2):
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(err):
                self.assertEqual(gm.cmd_flush(m, argparse.Namespace(action="stop")), gm.EXIT_FAIL)
        self.assertEqual([s["tp"] for s in sock.sent], ["req:flush:stop"])
        self.assertIn("brew stop", err.getvalue())


class ScreenTests(unittest.TestCase):
    """What gm.py makes of the display's list of objects (fork/display/RemoteScreen.h)."""

    def ui(self):
        objects = [
            {"layer": "screen", "type": "label", "d": 2, "x": 51, "y": 23, "w": 74, "h": 37, "text": "Brew"},
            {"layer": "top", "type": "obj", "d": 1, "x": 0, "y": 21, "w": 536, "h": 219, "press": True, "covers": True},
            {"layer": "top", "type": "obj", "d": 6, "x": 6, "y": 39, "w": 122, "h": 122, "press": True, "covers": True},
            {"layer": "top", "type": "obj", "d": 6, "x": 89, "y": 120, "w": 42, "h": 42, "press": True, "covers": True},
            {"layer": "top", "type": "label", "d": 6, "x": 0, "y": 159, "w": 138, "h": 31, "text": "Alpha"},
            {"layer": "top", "type": "obj", "d": 6, "x": 140, "y": 39, "w": 122, "h": 122, "press": True, "covers": True},
            {"layer": "top", "type": "label", "d": 6, "x": 134, "y": 159, "w": 138, "h": 31, "text": "Beta"},
            {"layer": "top", "type": "obj", "d": 2, "x": 422, "y": 57, "w": 94, "h": 94, "press": True, "covers": True},
            {"layer": "top", "type": "label", "d": 3, "x": 452, "y": 80, "w": 40, "h": 48, "text": "Go"},
            {"layer": "top", "type": "label", "d": 1, "x": 5, "y": 0, "w": 43, "h": 31, "text": "93°"},
        ]
        return {"width": 536, "height": 240, "objects": gm.mark_shown(objects)}

    def test_a_text_under_another_screen_does_not_show(self):
        ui = self.ui()
        self.assertEqual([o["text"] for o in gm.screen_texts(ui)], ["93°", "Go", "Alpha", "Beta"])
        self.assertEqual(gm.screen_texts(ui, hidden=True)[1]["text"], "Brew")

    def test_a_text_off_the_panel_does_not_show(self):
        off = {"layer": "top", "type": "label", "d": 6, "x": 536, "y": 159, "w": 0, "h": 31, "text": "Gamma"}
        self.assertFalse(gm.mark_shown([off])[0]["shown"])

    def test_a_recording_too_short_for_its_action_is_refused(self):
        with self.assertRaises(gm.GmError):
            gm.screen_record(None, 0.05, lambda: None)

    def test_find_ignores_case_and_takes_a_part(self):
        ui = self.ui()
        self.assertEqual(len(gm.screen_find(ui, "alp")), 1)
        self.assertEqual(gm.screen_find(ui, "alp", exact=True), [])
        self.assertEqual(gm.screen_find(ui, "Brew"), [])

    def test_a_name_under_a_button_presses_that_button(self):
        ui = self.ui()
        (alpha,) = gm.screen_find(ui, "Alpha")
        (beta,) = gm.screen_find(ui, "Beta")
        self.assertEqual(gm.screen_press_point(ui, alpha), (67, 100))  # not the small badge beside the name
        self.assertEqual(gm.screen_press_point(ui, beta), (201, 100))

    def test_a_text_on_a_button_is_pressed_itself(self):
        ui = self.ui()
        (go,) = gm.screen_find(ui, "Go")
        self.assertEqual(gm.screen_press_point(ui, go), (472, 104))

    def test_a_text_with_no_button_is_pressed_itself(self):
        ui = self.ui()
        (temperature,) = gm.screen_find(ui, "93")
        self.assertEqual(gm.screen_press_point(ui, temperature), (26, 15))

    def test_a_build_without_the_routes_is_named(self):
        """The web server answers an unknown path with the web UI's page and 200."""
        page = (200, {"Content-Type": "text/html"}, b"<!doctype html>")
        m = mock.Mock()
        m.http.return_value = page
        for call in (lambda: gm.screen_tap(m, 1, 2), lambda: gm.screen_capture(m), lambda: gm.screen_record(m, 1)):
            with self.assertRaises(gm.GmError):
                call()
        m.http.return_value = (404, {}, b"")
        with self.assertRaises(gm.GmError):
            gm.screen_tap(m, 1, 2)
        m.http.return_value = (200, {"Content-Type": "text/plain"}, b"ok\n")
        gm.screen_tap(m, 1, 2)

    def test_the_hash_of_an_image(self):
        sha = bytes(range(32))
        image = bytearray(300)
        struct.pack_into("<I", image, 32, 0xABCD5432)
        image[176:208] = sha
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "firmware.bin")
            with open(path, "wb") as f:
                f.write(image)
            self.assertEqual(gm.image_elf_sha(path), sha.hex())
            with open(path, "wb") as f:
                f.write(bytes(300))
            with self.assertRaises(gm.GmError):
                gm.image_elf_sha(path)


if __name__ == "__main__":
    unittest.main()
