#!/usr/bin/env python3
"""gm.py: read and drive the live GaggiMate machine over Wi-Fi, from the command line.

One tool for tests and checks on the machine, so that agents do not rebuild a WebSocket client or a shot-file parser
in every session. It talks to the headless module the same way the web UI does: HTTP for settings, shot files and the
controller log, and the WebSocket /ws for status, profiles, modes and processes.

    python fork/scripts/bench/gm.py status                    the machine's state and readings, decoded
    python fork/scripts/bench/gm.py watch --seconds 60        one line per second; --jsonl FILE keeps every snapshot
    python fork/scripts/bench/gm.py wait "temp>=92" --timeout 900
    python fork/scripts/bench/gm.py mode brew                 standby | brew | steam | water | grind
    python fork/scripts/bench/gm.py brew start --max-seconds 45
    python fork/scripts/bench/gm.py shots --limit 5           recent shots; `shot ID` decodes one, --csv writes its samples
    python fork/scripts/bench/gm.py settings                  passwords redacted unless --show-secrets
    python fork/scripts/bench/gm.py set targetSteamTemp=145   any /api/settings field; KEY=@file reads the value from a file
    python fork/scripts/bench/gm.py log --follow              controller log (GM_REMOTE_LOG builds); `console S` sends a command
    python fork/scripts/bench/gm.py log --display --all       the display's own log (GM_DISPLAY_LOG builds)
    python fork/scripts/bench/gm.py update                    the versions of both boards; `update <tag>` installs that release
    python fork/scripts/bench/gm.py display ui                the texts the display shows; `display screenshot F`, `display tap`

Run `gm.py -h` or `gm.py <command> -h` for the rest. The host is gaggimate.local, or $GM_HOST, or --host; NAME:PORT
reaches the display simulator (`--host 127.0.0.1:8080`, fork/scripts/sim.sh).
Output is JSON unless a command says otherwise. Exit status: 0 done, 1 refused or not met, 2 machine not reachable.

Needs `websocket-client` for the WebSocket commands: python -m pip install --user websocket-client
Commands that run the pump or the heater act on a powered machine: see fork/scripts/bench/README.md before using them.
"""

import argparse
import csv
import datetime
import http.client
import json
import os
import re
import socket
import struct
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid

DEFAULT_HOST = os.environ.get("GM_HOST", "gaggimate.local")
DEFAULT_TIMEOUT_S = 5.0

MODES = {"standby": 0, "brew": 1, "steam": 2, "water": 3, "grind": 4}
MODE_NAMES = {v: k for k, v in MODES.items()}

EXIT_OK, EXIT_FAIL, EXIT_UNREACHABLE = 0, 1, 2

# A tag the module installs by name: any name that stays one path segment of the download URL, as gm_ota::isInstallableTag()
# in fork/lib/gm_update/src/OtaTag.h has it. Like upstream, no rule on the name itself (releasing.md section 3.1).
RELEASE_TAG = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]{0,31}")
# A tag that reads as a version is what its build reports (release_fork.sh stamps the tag; a build at a tag describes as
# it). Any other name, such as "nightly", says nothing about the version the build reports.
VERSION_TAG = re.compile(r"v\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?")
# The module's update phases (lib/OTA/src/GitHubOTA.h).
OTA_PHASE_FINISHED, OTA_PHASE_FAILED = 4, 5
# The controller's version crosses J1 in 24 bytes, so the module reports at most this much of it.
CONTROLLER_VERSION_CHARS = 23
# Between two looks at a module that is installing or restarting.
UPDATE_POLL_S = 3.0

# Settings fields whose values are secrets (Wi-Fi, access point and Home Assistant passwords).
SECRET_KEY = re.compile(r"pass|secret|token|psk", re.IGNORECASE)
REDACTED = "<redacted>"


class GmError(Exception):
    """A failure to report to the user, with the exit status to use."""

    def __init__(self, message, status=EXIT_FAIL):
        super().__init__(message)
        self.status = status


# ---------------------------------------------------------------------------------------------------------------------
# Status decoding (evt:status, WebSocketHandler::publishState and ::publishTelemetry)
# ---------------------------------------------------------------------------------------------------------------------

# Short WebSocket key -> readable name. Keys not listed here are kept under "other".
STATUS_FIELDS = {
    "ct": "temp",
    "tt": "target_temp",
    "cst": "steam_temp",
    "tst": "target_steam_temp",
    "pr": "pressure",
    "pt": "target_pressure",
    "fl": "flow",
    "tf": "target_flow",
    "pf": "puck_flow",
    "pkr": "puck_resistance",
    "wp": "water_pumped",
    "pw": "pump_power",
    "hp": "heater_power",
    "cw": "weight",
    "bw": "bluetooth_weight",
    "wl": "water_level",
    "tof": "tof_distance",
    "lnk": "link",
    "lat": "latency_ms",
    "rssi": "rssi",
    "rtx": "retransmits",
    "p": "profile",
    "puid": "profile_id",
    "sa": "steam_heater_active",
    "sca": "steam_controls_available",
    "db": "dual_boiler",
    "cp": "has_pressure_sensor",
    "cd": "has_dimming",
    "gp": "has_grinder",
    "hs": "has_hardware_scale",
    "scaleSource": "scale_source",
    "led": "has_led_control",
    "tofc": "has_tof",
    "awl": "has_water_level_percent",
    "sd": "sd_card",
    "hl": "headless",
    "htl": "has_tank_level",
    "tlo": "tank_ok",
    "hsl": "has_steam_level",
    "sbl": "steam_boiler_low",
    "tw": "target_weight",
    "bta": "volumetric_available",
    "bt": "volumetric_brew",
    "btd": "brew_target_duration_ms",
    "gtd": "grind_target_duration",
    "gtv": "grind_target_volume",
    "gt": "volumetric_grind",
    "gact": "grind_active",
    "up": "update_available",
    "bc": "bluetooth_scale_connected",
    "sbat": "scale_battery",
}

# Fields shown by `status` without --all; the rest are capabilities and rarely change.
STATUS_SUMMARY = [
    "mode", "state", "state_message", "error", "profile", "profile_id", "temp", "target_temp", "pressure",
    "target_pressure", "flow", "target_flow", "weight", "water_pumped", "pump_power", "heater_power", "steam_temp",
    "target_steam_temp", "steam_heater_active", "tank_ok", "link", "latency_ms", "retransmits", "warnings", "process",
]

PROCESS_FIELDS = {"a": "active", "s": "stage", "l": "phase", "e": "elapsed_ms", "tt": "target_type",
                  "pt": "phase_target", "pp": "phase_progress", "u": "utility"}


def decode_process(raw):
    if not raw:
        return None
    out = {}
    for key, value in raw.items():
        name = PROCESS_FIELDS.get(key, key)
        out[name] = bool(value) if name in ("active", "utility") else value
    return out


def decode_status(raw):
    """Turn a merged evt:status message into readable names. Missing keys stay missing."""
    out = {}
    other = {}
    for key, value in raw.items():
        if key in ("tp",):
            continue
        if key == "m":
            out["mode"] = MODE_NAMES.get(value, value)
        elif key == "sys":
            out["state"] = value.get("s")
            out["state_message"] = value.get("m") or ""
            out["error"] = value.get("c", 0)
        elif key == "warn":
            # a = the condition holds, l = its configured level (0 off, 1 warn, 2 error); list the ones shown.
            out["warnings"] = [w.get("k") for w in value if w.get("a") and (w.get("l") or 0) > 0]
        elif key == "process":
            out["process"] = decode_process(value)
        elif key in STATUS_FIELDS:
            out[STATUS_FIELDS[key]] = value
        else:
            other[key] = value
    if other:
        out["other"] = other
    return out


# Steam boiler readings mean nothing on a single-boiler machine (they read 0); the summary leaves them out there.
DUAL_BOILER_ONLY = ("steam_temp", "target_steam_temp", "steam_heater_active")


def summarize_status(status):
    skip = DUAL_BOILER_ONLY if status.get("dual_boiler") is False else ()
    return {k: status[k] for k in STATUS_SUMMARY if k in status and k not in skip}


def lookup(status, path):
    """Read a dotted path such as process.active from a decoded status; None when absent."""
    value = status
    for part in path.split("."):
        if not isinstance(value, dict) or part not in value:
            return None
        value = value[part]
    return value


# Field and operator only: the value is cut with strip(). A pattern that also matched the value between optional
# spaces could split a run of spaces in many ways and backtrack in quadratic time.
CONDITION = re.compile(r"\s*([A-Za-z_][\w.]*)\s*(<=|>=|==|!=|<|>|=)")


def parse_condition(text):
    """Parse "temp>=92" into (path, op, value). Raises GmError on bad syntax."""
    match = CONDITION.match(text)
    value = text[match.end():].strip() if match else ""
    if not match or "\n" in value:
        raise GmError(f"cannot read condition {text!r}: use FIELD OP VALUE, e.g. temp>=92 or state==ready")
    path, op = match.groups()
    return path, "==" if op == "=" else op, value


def _coerce(text):
    lowered = text.lower()
    if lowered in ("true", "false"):
        return lowered == "true"
    if lowered in ("null", "none"):
        return None
    try:
        return float(text)
    except ValueError:
        return text


def check_condition(status, condition):
    path, op, wanted_text = condition
    actual = lookup(status, path)
    wanted = _coerce(wanted_text)
    if op in ("==", "!="):
        if isinstance(wanted, bool) or wanted is None:
            same = (bool(actual) == wanted) if isinstance(wanted, bool) else actual is None
        elif isinstance(wanted, float) and isinstance(actual, (int, float)) and not isinstance(actual, bool):
            same = abs(actual - wanted) < 1e-9
        else:
            same = str(actual).lower() == str(wanted_text).lower()
        return same if op == "==" else not same
    if not isinstance(actual, (int, float)) or isinstance(actual, bool) or not isinstance(wanted, float):
        return False
    return {"<": actual < wanted, "<=": actual <= wanted, ">": actual > wanted, ">=": actual >= wanted}[op]


# ---------------------------------------------------------------------------------------------------------------------
# Shot history files (mirrors web/src/pages/ShotHistory/parseBinaryIndex.js and parseBinaryShot.js)
# ---------------------------------------------------------------------------------------------------------------------

INDEX_MAGIC = 0x58444953  # 'SIDX'
INDEX_HEADER_SIZE = 32
INDEX_ENTRY_SIZE = 128
SHOT_FLAG_COMPLETED, SHOT_FLAG_DELETED, SHOT_FLAG_HAS_NOTES = 0x01, 0x02, 0x04

SHOT_MAGIC = 0x544F4853  # 'SHOT'
SHOT_HEADER_V4, SHOT_HEADER_V5 = 128, 512
TRANSITIONS_OFFSET, TRANSITION_SIZE, MAX_TRANSITIONS = 110, 29, 12

# bit -> (name, signed, scale); bit 0 (tick) is handled separately.
SHOT_FIELDS = {
    1: ("tt", False, 10), 2: ("ct", False, 10), 3: ("tp", False, 10), 4: ("cp", False, 10),
    5: ("fl", True, 100), 6: ("tf", True, 100), 7: ("pf", True, 100), 8: ("vf", True, 100),
    9: ("v", False, 10), 10: ("ev", False, 10), 11: ("pr", False, 100), 12: ("si", False, None),
    13: ("wp", False, 10),
}
SHOT_FIELD_NAMES = {
    "t": "time_ms", "tt": "target_temp", "ct": "temp", "tp": "target_pressure", "cp": "pressure", "fl": "pump_flow",
    "tf": "target_flow", "pf": "puck_flow", "vf": "volumetric_flow", "v": "weight", "ev": "estimated_weight",
    "pr": "puck_resistance", "si": "system_info", "wp": "water_pumped",
}
EXIT_REASONS = {0: "unknown", 1: "volumetric target", 2: "pressure target", 3: "flow target", 4: "pumped target",
                5: "duration", 6: "safety timeout", 7: "aborted", 8: "hold released", 9: "ratio target"}


def _cstring(raw):
    return raw.split(b"\0", 1)[0].decode("utf-8", errors="replace")


def parse_index(data, include_deleted=False):
    """Parse index.bin or recent.bin into a list of shot entries."""
    if len(data) < INDEX_HEADER_SIZE:
        raise GmError("shot index too small")
    magic, _version, entry_size, count, _next_id = struct.unpack_from("<IHHII", data, 0)
    if magic != INDEX_MAGIC:
        raise GmError(f"bad shot index magic 0x{magic:08x}")
    if entry_size != INDEX_ENTRY_SIZE:
        raise GmError(f"unsupported shot index entry size {entry_size}")
    if len(data) < INDEX_HEADER_SIZE + count * INDEX_ENTRY_SIZE:
        raise GmError("shot index truncated")
    entries = []
    for i in range(count):
        base = INDEX_HEADER_SIZE + i * INDEX_ENTRY_SIZE
        shot_id, epoch, duration, volume, rating, flags = struct.unpack_from("<IIIHBB", data, base)
        profile_id = _cstring(data[base + 16:base + 48])
        profile_name = _cstring(data[base + 48:base + 96])
        avg_temp, max_pressure, avg_flow = struct.unpack_from("<HHH", data, base + 96)
        if flags & SHOT_FLAG_DELETED and not include_deleted:
            continue
        entries.append({
            "id": shot_id,
            "time": _iso(epoch),
            "duration_s": round(duration / 1000, 1),
            "weight": volume / 10 if volume else None,
            "rating": rating,
            "profile": profile_name,
            "profile_id": profile_id,
            "avg_temp": avg_temp / 10 if avg_temp else None,
            "max_pressure": max_pressure / 10 if max_pressure else None,
            "avg_flow": avg_flow / 100 if avg_flow else None,
            "completed": bool(flags & SHOT_FLAG_COMPLETED),
            "has_notes": bool(flags & SHOT_FLAG_HAS_NOTES),
            **({"deleted": True} if flags & SHOT_FLAG_DELETED else {}),
        })
    return entries


def _iso(epoch):
    if not epoch:
        return None
    return datetime.datetime.fromtimestamp(epoch).isoformat(timespec="seconds")


def parse_shot(data):
    """Parse one .slog file into a header dict and a list of samples with readable names."""
    if len(data) < 16:
        raise GmError("shot file too small")
    magic, version, sample_size, header_size = struct.unpack_from("<IBBH", data, 0)
    if magic != SHOT_MAGIC:
        raise GmError(f"bad shot file magic 0x{magic:08x}")
    expected_header = SHOT_HEADER_V4 if version <= 4 else SHOT_HEADER_V5
    if len(data) < expected_header or header_size != expected_header:
        raise GmError(f"shot file header does not match version {version}")
    sample_interval, = struct.unpack_from("<H", data, 8)
    fields_mask, sample_count, duration, epoch = struct.unpack_from("<IIII", data, 12)
    profile_id = _cstring(data[28:60])
    profile_name = _cstring(data[60:108])
    final_weight, = struct.unpack_from("<H", data, 108)

    transitions = []
    final_exit = 0
    brew_delay = 0
    if version >= 5:
        count_offset = TRANSITIONS_OFFSET + MAX_TRANSITIONS * TRANSITION_SIZE
        transition_count, final_exit = struct.unpack_from("<BB", data, count_offset)
        brew_delay, = struct.unpack_from("<H", data, count_offset + 2)
        for i in range(min(transition_count, MAX_TRANSITIONS)):
            offset = TRANSITIONS_OFFSET + i * TRANSITION_SIZE
            sample_index, phase_number, reason = struct.unpack_from("<HBB", data, offset)
            transitions.append({"sample": sample_index, "phase": phase_number,
                                "name": _cstring(data[offset + 4:offset + 29]),
                                "exit_reason": EXIT_REASONS.get(reason, "unknown")})

    legacy_scale_v6 = version == 6 and sample_size == 26 and fields_mask == 0x1FFF
    elapsed_ms = version >= 6 and not legacy_scale_v6
    bits = [b for b in range(32) if fields_mask & (1 << b)]
    expected_sample = len(bits) * 2 + (2 if elapsed_ms else 0)
    if sample_size != expected_sample:
        raise GmError(f"shot file sample size {sample_size} does not match its field mask ({expected_sample})")

    data_bytes = len(data) - header_size
    available = data_bytes // sample_size if sample_size else 0
    count = min(sample_count, available) if sample_count else available
    samples = []
    for i in range(count):
        offset = header_size + i * sample_size
        sample = {}
        for bit in bits:
            if bit == 0:
                if elapsed_ms:
                    raw, = struct.unpack_from("<I", data, offset)
                    offset += 4
                    sample["t"] = raw
                else:
                    raw, = struct.unpack_from("<H", data, offset)
                    offset += 2
                    sample["t"] = raw * sample_interval
                continue
            name, signed, scale = SHOT_FIELDS.get(bit, (f"unknown_{bit}", False, None))
            raw, = struct.unpack_from("<h" if signed else "<H", data, offset)
            offset += 2
            sample[name] = raw / scale if scale else raw
        if transitions:
            phase = next((t for t in reversed(transitions) if i >= t["sample"]), None)
            sample["phase"] = phase["name"] if phase else ""
        samples.append({SHOT_FIELD_NAMES.get(k, k): v for k, v in sample.items()})

    trailing = data_bytes - available * sample_size
    incomplete = sample_count == 0 or trailing != 0 or sample_count > available
    last_t = samples[-1]["time_ms"] if samples and "time_ms" in samples[-1] else 0
    last_weight = samples[-1].get("weight", 0) if samples else 0
    header = {
        "version": version,
        "profile": profile_name,
        "profile_id": profile_id,
        "time": _iso(epoch),
        "duration_s": round((duration if duration and not incomplete else last_t) / 1000, 1),
        "weight": final_weight / 10 if final_weight else (last_weight or None),
        "samples": len(samples),
        "sample_interval_ms": sample_interval,
        "incomplete": incomplete,
        "exit_reason": EXIT_REASONS.get(final_exit, "unknown"),
        "brew_delay_ms": brew_delay,
        "phases": transitions,
    }
    return header, samples


def shot_stats(samples):
    """Peak and average readings over a shot's samples, for a quick look without the full curve."""
    stats = {}
    for key in ("pressure", "pump_flow", "puck_flow", "temp", "weight"):
        values = [s[key] for s in samples if key in s]
        if values:
            stats[key] = {"min": round(min(values), 2), "max": round(max(values), 2),
                          "avg": round(sum(values) / len(values), 2)}
    return stats


def redact(value, show_secrets=False, secret=False):
    """Replace secret settings values with a marker; nested objects too. Every string under a secret key is secret, so the
    before and after values that `set` shows for a password are hidden as well."""
    if show_secrets:
        return value
    if isinstance(value, dict):
        return {key: redact(item, secret=secret or bool(SECRET_KEY.search(key))) for key, item in value.items()}
    if isinstance(value, list):
        return [redact(item, secret=secret) for item in value]
    if secret and isinstance(value, str):
        return REDACTED if value and value != "---unchanged---" else value
    return value


def parse_assignments(items):
    """Turn KEY=VALUE arguments into a dict; KEY=@path reads VALUE from a file (keeps secrets off the command line)."""
    fields = {}
    for item in items:
        if "=" not in item:
            raise GmError(f"expected KEY=VALUE, got {item!r}")
        key, value = item.split("=", 1)
        key = key.strip()
        if not key:
            raise GmError(f"empty key in {item!r}")
        if value.startswith("@"):
            with open(value[1:], "r", encoding="utf-8") as f:
                value = f.read().rstrip("\r\n")
        fields[key] = value
    return fields


# ---------------------------------------------------------------------------------------------------------------------
# Connection
# ---------------------------------------------------------------------------------------------------------------------

def split_host(host):
    """("name", port) from "name" or "name:port". The display simulator serves on 127.0.0.1:8080 (fork/scripts/sim.sh).
    IPv6 addresses are refused: the module is reached over IPv4 only (address())."""
    name, sep, port = host.rpartition(":")
    if not sep:
        return host, 80
    if not name or ":" in name or not port.isdigit() or not 0 < int(port) < 65536:
        raise GmError(f"bad host {host!r}: expected NAME or NAME:PORT")
    return name, int(port)


class Machine:
    """One connection to the module: HTTP calls and a lazily opened WebSocket that keeps the latest status."""

    def __init__(self, host, timeout=DEFAULT_TIMEOUT_S):
        self.host = host
        self.timeout = timeout
        self._address = None
        self._ws = None
        self.raw_status = {}
        self.events = []  # non-status messages seen while waiting, newest last
        self.watch = None  # called with the decoded status after every status message

    # Resolve once: Windows can take a second or more per mDNS lookup, and every HTTP call would repeat it. Returns
    # "IP" or "IP:PORT", ready to put into a URL.
    def address(self):
        if self._address is None:
            name, port = split_host(self.host)
            try:
                infos = socket.getaddrinfo(name, port, socket.AF_INET, socket.SOCK_STREAM)
            except socket.gaierror:
                raise GmError(f"cannot find {name} on the network: is the machine on and on Wi-Fi?",
                              EXIT_UNREACHABLE) from None
            ip = infos[0][4][0]
            self._address = ip if port == 80 else f"{ip}:{port}"
        return self._address

    def http(self, method, path, form=None, timeout=None):
        """Return (status, headers, body bytes). Raises GmError when the module does not answer."""
        url = f"http://{self.address()}{path}"
        data = urllib.parse.urlencode(form).encode() if form is not None else None
        request = urllib.request.Request(url, data=data, method=method)
        if data is not None:
            request.add_header("Content-Type", "application/x-www-form-urlencoded")
        try:
            with urllib.request.urlopen(request, timeout=timeout or self.timeout) as response:
                return response.status, response.headers, response.read()
        except urllib.error.HTTPError as e:
            with e:  # closed here, or Python warns about the open response
                return e.code, e.headers, e.read()
        # Before HTTPException, its base: a path http.client refuses (one with a space) never reached the machine.
        except (http.client.InvalidURL, ValueError) as e:
            raise GmError(f"bad request path {path!r}: {e}") from None
        except (urllib.error.URLError, http.client.HTTPException, OSError) as e:
            raise GmError(f"{self.host} did not answer {method} {path}: {e}", EXIT_UNREACHABLE) from None

    def http_json(self, method, path, form=None):
        status, _headers, body = self.http(method, path, form)
        if status >= 400:
            raise GmError(f"{method} {path} answered {status}: {body.decode(errors='replace').strip()}")
        return json.loads(body)

    def _socket(self):
        if self._ws is None:
            try:
                import websocket  # websocket-client
            except ImportError:
                raise GmError("this command needs websocket-client: python -m pip install --user websocket-client")
            try:
                self._ws = websocket.create_connection(f"ws://{self.address()}/ws", timeout=self.timeout)
            except (OSError, websocket.WebSocketException) as e:
                raise GmError(f"cannot open the WebSocket on {self.host}: {e}", EXIT_UNREACHABLE) from None
        return self._ws

    def reset(self):
        """Forget the connection and what it told us, for a module that restarts."""
        self.close()
        self._address = None
        self.raw_status = {}
        self.events = []

    def close(self):
        if self._ws is not None:
            try:
                self._ws.close()
            except Exception:
                pass
            self._ws = None

    def send(self, message):
        import websocket

        try:
            self._socket().send(json.dumps(message))
        except (OSError, websocket.WebSocketException) as e:
            raise GmError(f"lost the WebSocket to {self.host}: {e}", EXIT_UNREACHABLE) from None

    def receive(self, timeout):
        """Return the next message (dict), or None after `timeout` seconds. Status messages update raw_status."""
        import websocket

        ws = self._socket()
        ws.settimeout(max(timeout, 0.01))
        try:
            text = ws.recv()
        except (websocket.WebSocketTimeoutException, TimeoutError):
            return None
        except (OSError, websocket.WebSocketException) as e:
            raise GmError(f"lost the WebSocket to {self.host}: {e}", EXIT_UNREACHABLE) from None
        try:
            message = json.loads(text)
        except (TypeError, ValueError):
            return None
        if message.get("tp") == "evt:status":
            self.raw_status.update(message)
            if self.watch:
                self.watch(decode_status(self.raw_status))
        else:
            self.events.append(message)
            del self.events[:-50]
        return message

    def pump(self, seconds):
        """Read messages for `seconds`, keeping the status current."""
        deadline = time.monotonic() + seconds
        while (remaining := deadline - time.monotonic()) > 0:
            self.receive(remaining)

    def request(self, tp, fields=None, timeout=None):
        """Send a request with a request id and return its matching response."""
        rid = uuid.uuid4().hex[:12]
        self.send({**(fields or {}), "tp": tp, "rid": rid})
        deadline = time.monotonic() + (timeout or self.timeout)
        while (remaining := deadline - time.monotonic()) > 0:
            message = self.receive(remaining)
            if message and message.get("rid") == rid:
                self.events.remove(message)
                return message
        raise GmError(f"no answer to {tp} within {timeout or self.timeout:.0f} s")

    def status(self, timeout=None):
        """Wait until both halves of evt:status (state and readings) have arrived; return the decoded status."""
        deadline = time.monotonic() + (timeout or self.timeout)
        while not ("m" in self.raw_status and "ct" in self.raw_status):
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise GmError("the module sent no full status in time")
            self.receive(remaining)
        return decode_status(self.raw_status)

    def wait_for(self, conditions, timeout, on_tick=None):
        """Wait until every condition holds. Returns (met, status)."""
        deadline = time.monotonic() + timeout
        status = self.status()
        while True:
            if all(check_condition(status, c) for c in conditions):
                return True, status
            if on_tick:
                on_tick(status)
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return False, status
            self.receive(min(remaining, 1.0))
            status = decode_status(self.raw_status)


# ---------------------------------------------------------------------------------------------------------------------
# Commands
# ---------------------------------------------------------------------------------------------------------------------

def emit(value):
    print(json.dumps(value, indent=2, ensure_ascii=False))


def now_stamp():
    return datetime.datetime.now().strftime("%H:%M:%S")


def line_for(status):
    """One readable line of the readings that matter during a test."""
    def number(key):
        value = status.get(key)
        return value if isinstance(value, (int, float)) and not isinstance(value, bool) else None

    parts = [now_stamp(), f"{status.get('mode', '?')}/{status.get('state', '?')}"]
    if number("temp") is not None:
        target = number("target_temp")
        parts.append(f"T={number('temp'):.1f}" + (f"/{target:.0f}C" if target is not None else "C"))
    for key, fmt in (("pressure", "P={:.2f}bar"), ("flow", "F={:.2f}ml/s"), ("weight", "W={:.1f}g"),
                     ("pump_power", "pump={:g}"), ("heater_power", "heat={:g}")):
        if number(key) is not None:
            parts.append(fmt.format(number(key)))
    process = status.get("process")
    if process and (process.get("active") or process.get("stage")):
        state = "running" if process.get("active") else "done"
        words = [process.get("stage"), process.get("phase"), state, f"{(process.get('elapsed_ms') or 0) / 1000:.1f}s"]
        parts.append("[" + " ".join(w for w in words if w) + "]")
    if status.get("warnings"):
        parts.append("warn=" + ",".join(status["warnings"]))
    if status.get("error"):
        parts.append(f"error={status['error']}")
    return " ".join(parts)


def cmd_status(m, args):
    if args.http:
        emit(m.http_json("GET", "/api/status"))
        return EXIT_OK
    status = m.status()
    if args.raw:
        emit(m.raw_status)
    else:
        emit(status if args.all else summarize_status(status))
    return EXIT_OK


def cmd_watch(m, args):
    out = open(args.jsonl, "a", encoding="utf-8") if args.jsonl else None
    try:
        end = time.monotonic() + args.seconds if args.seconds else None
        m.status()
        while end is None or time.monotonic() < end:
            status = decode_status(m.raw_status)
            print(line_for(status), flush=True)
            if out:
                out.write(json.dumps({"time": datetime.datetime.now().isoformat(timespec="milliseconds"),
                                      **status}, ensure_ascii=False) + "\n")
                out.flush()
            m.pump(args.every)
    except KeyboardInterrupt:
        pass
    finally:
        if out:
            out.close()
    return EXIT_OK


def cmd_wait(m, args):
    conditions = [parse_condition(c) for c in args.conditions]
    last = [0.0]

    def tick(status):
        if args.verbose and time.monotonic() - last[0] >= args.every:
            last[0] = time.monotonic()
            print(line_for(status), file=sys.stderr, flush=True)

    met, status = m.wait_for(conditions, args.timeout, tick)
    emit({"met": met, "conditions": args.conditions, "status": summarize_status(status)})
    return EXIT_OK if met else EXIT_FAIL


def _require_ready(status):
    if status.get("state") != "ready":
        raise GmError(f"the machine is not ready (state {status.get('state')!r}: {status.get('state_message')!r})")


def _process_active(status):
    return bool((status.get("process") or {}).get("active"))


def _require_no_process(status):
    # The module reports "ready" while a process runs and ignores an activation then, so this command would take that
    # process for its own and could stop it at its own time limit.
    if _process_active(status):
        kind = "flush" if (status.get("process") or {}).get("utility") else "brew"
        raise GmError(f"a {kind} is already running; stop it first")


def _wait_inactive(m, timeout):
    """Read status messages until no process is active; True if that happened within `timeout` seconds."""
    deadline = time.monotonic() + timeout
    while _process_active(decode_status(m.raw_status)):
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            return False
        m.receive(min(remaining, 0.5))
    return True


def set_mode(m, name, timeout=5.0):
    status = m.status()
    _require_ready(status)
    if status.get("mode") == name:
        return status
    m.send({"tp": "req:change-mode", "mode": MODES[name]})
    met, status = m.wait_for([("mode", "==", name)], timeout)
    if not met:
        raise GmError(f"the machine stayed in {status.get('mode')} mode")
    return status


def cmd_mode(m, args):
    status = set_mode(m, args.mode)
    emit(summarize_status(status))
    return EXIT_OK


def cmd_brew(m, args):
    if args.action == "stop":
        m.send({"tp": "req:process:deactivate"})
        m.pump(1.0)
        emit(summarize_status(m.status()))
        return EXIT_OK
    if args.action == "clear":
        m.send({"tp": "req:process:clear"})
        m.pump(1.0)
        emit(summarize_status(m.status()))
        return EXIT_OK

    status = m.status()
    _require_ready(status)
    _require_no_process(status)
    if args.profile:
        reply = m.request("req:profiles:select", {"id": args.profile})
        if reply.get("error"):
            raise GmError(f"cannot select profile {args.profile}: {reply['error']}")
    set_mode(m, "brew")
    m.events.clear()
    try:
        followed = _brew_activate_and_follow(m, args)
    except KeyboardInterrupt:
        # Ctrl+C from the activation until the brew ends, the wait for the start included, stops the brew: the module keeps
        # a process running when this WebSocket closes.
        m.send({"tp": "req:process:deactivate"})
        print("gm.py: interrupted; brew stopped", file=sys.stderr)
        raise
    if followed is None:
        return EXIT_OK  # --no-follow: the brew runs on, as asked
    started, stopped_by_us = followed

    # The brew has ended. From here a Ctrl+C only ends the wait for the shot record: a process running now is not ours.
    result = {"stopped_by_gm": stopped_by_us, "elapsed_s": round(time.monotonic() - started, 1)}
    deadline = time.monotonic() + args.save_timeout
    while time.monotonic() < deadline:
        saved = next((e for e in m.events if e.get("tp") == "evt:history-shot-saved"), None)
        if saved:
            result["shot_id"] = saved.get("id")
            break
        m.receive(deadline - time.monotonic())
    stats = next((e for e in m.events if e.get("tp") == "evt:shot-finished-stats"), None)
    if stats:
        result["max_pressure"] = stats.get("maxPressure")
        result["avg_flow"] = stats.get("avgFlow")
    result["status"] = summarize_status(decode_status(m.raw_status))
    emit(result)
    return EXIT_OK


def _brew_activate_and_follow(m, args):
    """Activate and follow until the brew ends. Returns (start time, whether gm.py stopped it), or None with --no-follow."""
    m.send({"tp": "req:process:activate", "ignoreWarnings": bool(args.ignore_warnings)})

    # The process shows up in the next status, or the module asks for confirmation of an error-level warning.
    deadline = time.monotonic() + 5.0
    while time.monotonic() < deadline:
        m.receive(0.5)
        confirm = next((e for e in m.events if e.get("tp") == "evt:brew:confirm"), None)
        if confirm:
            m.send({"tp": "req:brew:confirm:cancel"})
            warnings = [w.get("k") for w in confirm.get("warn", [])]
            raise GmError(f"the machine asks to confirm warnings {warnings}; cancelled. Use --ignore-warnings to go on.")
        process = decode_status(m.raw_status).get("process")
        if process and process.get("active"):
            break
    else:
        raise GmError("the brew did not start within 5 s")

    if args.no_follow:
        emit(summarize_status(decode_status(m.raw_status)))
        return None

    started = time.monotonic()
    stopped_by_us = False
    last_line = 0.0
    while True:
        m.receive(0.5)
        status = decode_status(m.raw_status)
        process = status.get("process") or {}
        if not args.quiet and time.monotonic() - last_line >= 1.0:
            last_line = time.monotonic()
            print(line_for(status), file=sys.stderr, flush=True)
        if not process.get("active"):
            break
        if args.max_seconds and time.monotonic() - started >= args.max_seconds:
            m.send({"tp": "req:process:deactivate"})
            stopped_by_us = True
            m.pump(1.0)
            break
    return started, stopped_by_us


FLUSH_STOP_WAIT_S = 5.0  # the drain after a released hold-to-flush takes 1 s


def cmd_flush(m, args):
    if args.action == "stop":
        # req:flush:stop releases a hold-to-flush (flush duration 0): its pump phase ends and its 1 s drain runs. It leaves
        # a timed flush, a descale, a backflush and a brew alone. The status cannot tell a timed flush from the other
        # utility processes, so gm.py does not end one here; `gm.py brew stop` ends any process. Success means that no
        # process runs any more, never that the request was merely accepted.
        status = m.status()
        if not _process_active(status):
            # Nothing to stop, and nothing sent: a deactivate would also clear the last process, which can cut short the
            # shot record's last weight samples.
            emit({"success": True, "status": summarize_status(status)})
            return EXIT_OK
        if not (status.get("process") or {}).get("utility"):
            raise GmError("a brew is running, not a flush: stop it with gm.py brew stop")
        m.request("req:flush:stop")
        stopped = _wait_inactive(m, FLUSH_STOP_WAIT_S)
        if not stopped:
            print("gm.py: the process runs on: a timed flush, a descale or a backflush is not released; gm.py brew stop "
                  "ends any process", file=sys.stderr)
        emit({"success": stopped, "status": summarize_status(decode_status(m.raw_status))})
        return EXIT_OK if stopped else EXIT_FAIL
    set_mode(m, "brew")
    reply = m.request("req:flush:start")
    m.pump(1.0)
    emit({"success": reply.get("success", False), "status": summarize_status(m.status())})
    return EXIT_OK if reply.get("success") else EXIT_FAIL


def cmd_simple(tp):
    def run(m, _args):
        m.status()
        m.send({"tp": tp})
        m.pump(1.0)
        emit(summarize_status(decode_status(m.raw_status)))
        return EXIT_OK
    return run


def cmd_temp(m, args):
    m.status()
    for _ in range(args.steps):
        m.send({"tp": "req:raise-temp" if args.direction == "up" else "req:lower-temp"})
        m.pump(0.2)
    m.pump(1.0)
    emit(summarize_status(decode_status(m.raw_status)))
    return EXIT_OK


def cmd_autotune(m, args):
    status = m.status()
    _require_ready(status)
    m.events.clear()
    m.send({"tp": "req:autotune-start", "time": args.time, "samples": args.samples, "wattage": args.wattage})
    if args.no_follow:
        emit({"started": True})
        return EXIT_OK
    deadline = time.monotonic() + args.timeout
    last_line = 0.0
    while time.monotonic() < deadline:
        m.receive(1.0)
        for event in m.events:
            if event.get("tp") == "evt:autotune-result":
                emit({"result": "done", "pid": event.get("pid")})
                return EXIT_OK
            if event.get("tp") == "evt:autotune-failed":
                emit({"result": "failed"})
                return EXIT_FAIL
        if time.monotonic() - last_line >= 10:
            last_line = time.monotonic()
            print(line_for(decode_status(m.raw_status)), file=sys.stderr, flush=True)
    raise GmError(f"no autotune result within {args.timeout} s; it may still be running")


def cmd_profiles(m, args):
    reply = m.request("req:profiles:list", {"minimal": not args.full}, timeout=15)
    if reply.get("error"):
        raise GmError(reply["error"])
    status = m.status()
    selected = status.get("profile_id")
    profiles = reply.get("profiles", [])
    if not args.full:
        profiles = [{**p, **({"selected": True} if p.get("id") == selected else {})} for p in profiles]
    emit(profiles)
    return EXIT_OK


def cmd_profile(m, args):
    if args.action == "show":
        reply = m.request("req:profiles:load", {"id": args.target}, timeout=10)
        if reply.get("error"):
            raise GmError(f"{args.target}: {reply['error']}")
        emit(reply.get("profile"))
        return EXIT_OK
    if args.action == "save":
        with open(args.target, "r", encoding="utf-8") as f:
            profile = json.load(f)
        reply = m.request("req:profiles:save", {"profile": profile}, timeout=10)
        if reply.get("error"):
            raise GmError(reply["error"])
        emit({"saved": (reply.get("profile") or {}).get("id")})
        return EXIT_OK
    tp = {"select": "req:profiles:select", "delete": "req:profiles:delete", "favorite": "req:profiles:favorite",
          "unfavorite": "req:profiles:unfavorite"}[args.action]
    reply = m.request(tp, {"id": args.target}, timeout=10)
    if reply.get("error"):
        raise GmError(f"{args.action} {args.target}: {reply['error']}")
    emit({args.action: args.target, "ok": True})
    return EXIT_OK


def cmd_shots(m, args):
    if args.all:
        status, _h, body = m.http("GET", "/api/history/index.bin", timeout=30)
    else:
        status, _h, body = m.http("GET", f"/api/history/recent.bin?limit={args.limit}")
    if status >= 400:
        raise GmError(f"shot index answered {status}: {body.decode(errors='replace').strip()}")
    entries = parse_index(body, include_deleted=args.deleted)
    if args.all:
        entries = sorted(entries, key=lambda e: e["id"], reverse=True)
    emit(entries)
    return EXIT_OK


def fetch_shot(m, shot_id):
    status, _h, body = m.http("GET", f"/api/history/{shot_id:06d}.slog", timeout=30)
    if status >= 400:
        raise GmError(f"shot {shot_id} answered {status}: {body.decode(errors='replace').strip()}")
    return parse_shot(body)


def cmd_shot(m, args):
    if args.action == "notes":
        reply = m.request("req:history:notes:get", {"id": str(args.id)})
        emit(reply.get("notes"))
        return EXIT_OK
    if args.action == "delete":
        reply = m.request("req:history:delete", {"id": str(args.id)})
        if reply.get("error"):
            raise GmError(reply["error"])
        emit({"deleted": args.id})
        return EXIT_OK
    header, samples = fetch_shot(m, args.id)
    result = {"id": args.id, **header, "stats": shot_stats(samples)}
    if args.csv:
        keys = []
        for sample in samples:
            keys.extend(k for k in sample if k not in keys)
        with open(args.csv, "w", newline="", encoding="utf-8") as f:
            writer = csv.DictWriter(f, fieldnames=keys)
            writer.writeheader()
            writer.writerows(samples)
        result["csv"] = args.csv
    if args.samples:
        result["samples_data"] = samples
    emit(result)
    return EXIT_OK


def cmd_settings(m, args):
    settings = m.http_json("GET", "/api/settings")
    if args.keys:
        missing = [k for k in args.keys if k not in settings]
        if missing:
            raise GmError(f"no such settings: {', '.join(missing)}")
        settings = {k: settings[k] for k in args.keys}
    emit(redact(settings, args.show_secrets))
    return EXIT_OK


def cmd_set(m, args):
    fields = parse_assignments(args.assignments)
    before = m.http_json("GET", "/api/settings")
    unknown = [k for k in fields if k not in before]
    if unknown and not args.force:
        raise GmError(f"not in /api/settings: {', '.join(unknown)} (use --force to send anyway)")
    status, _h, body = m.http("POST", "/api/settings", form=fields)
    if status >= 400:
        raise GmError(f"settings answered {status}: {body.decode(errors='replace').strip()}")
    after = m.http_json("GET", "/api/settings")
    changes = {k: {"before": before.get(k), "after": after.get(k)} for k in fields}
    emit(redact(changes, args.show_secrets))
    return EXIT_OK


def cmd_log(m, args):
    path, missing = "/api/controller/log", "no controller log: both boards need a GM_REMOTE_LOG build"
    if args.display:
        path, missing = "/api/display/log", "no display log: the module needs a GM_DISPLAY_LOG build"
    since = 0 if args.all else args.since
    end = time.monotonic() + args.seconds if args.seconds else None
    while True:
        query = f"?since={since}" if since is not None else ""
        status, headers, body = m.http("GET", f"{path}{query}")
        if status == 404:
            raise GmError(missing)
        if status >= 400:
            raise GmError(f"the log answered {status}")
        text = body.decode("utf-8", errors="replace")
        if args.tail and since is None:
            text = "\n".join(text.splitlines()[-args.tail:]) + ("\n" if text else "")
        sys.stdout.write(text)
        sys.stdout.flush()
        since = int(headers.get("X-Log-Next", 0))
        if args.all and body:
            continue  # one answer holds 16 KB
        if not args.follow or (end is not None and time.monotonic() >= end):
            link = headers.get("X-Log-Link")
            print(f"## next={since}" + (f" link={link}" if link else ""), file=sys.stderr)
            return EXIT_OK
        time.sleep(0.5)


def cmd_console(m, args):
    # Read once to learn where the log ends now; the answer is whatever arrives after that.
    status, headers, _b = m.http("GET", "/api/controller/log")
    if status == 404:
        raise GmError("no controller console: both boards need a GM_REMOTE_LOG build")
    since = int(headers.get("X-Log-Next", 0))
    status, _h, body = m.http("POST", "/api/controller/console", form={"cmd": args.command})
    if status == 404:
        raise GmError("no controller console: both boards need a GM_REMOTE_LOG build")
    if status != 202:
        raise GmError(f"console answered {status}: {body.decode(errors='replace').strip()}")
    time.sleep(args.wait)
    _s, _h, body = m.http("GET", f"/api/controller/log?since={since}")
    sys.stdout.write(body.decode("utf-8", errors="replace"))
    return EXIT_OK


def cmd_coredump(m, args):
    status, _h, body = m.http("GET", "/api/core-dump", timeout=60)
    if status == 404:
        emit({"core_dump": None})
        return EXIT_OK
    if status >= 400:
        raise GmError(f"core dump answered {status}")
    with open(args.out, "wb") as f:
        f.write(body)
    emit({"core_dump": args.out, "bytes": len(body)})
    return EXIT_OK


def request_path(path):
    """Accept "api/x" or "/api/x". Git Bash rewrites a leading-slash argument into a Windows path; refuse that clearly."""
    if re.match(r"^[A-Za-z]:[\\/]", path):
        raise GmError(f"{path!r} is a Windows path: Git Bash rewrote the leading slash. Write the path without it "
                      "(api/history/index.bin) or set MSYS_NO_PATHCONV=1")
    return path if path.startswith("/") else "/" + path


def cmd_http(m, args):
    form = parse_assignments(args.data) if args.data else None
    args.path = request_path(args.path)
    status, headers, body = m.http(args.method.upper(), args.path, form=form, timeout=30)
    if args.out:
        with open(args.out, "wb") as f:
            f.write(body)
        emit({"status": status, "bytes": len(body), "out": args.out})
        return EXIT_OK if status < 400 else EXIT_FAIL
    text = body.decode("utf-8", errors="replace")
    try:
        value = json.loads(text)
        if args.path.startswith("/api/settings"):
            value = redact(value, args.show_secrets)
        emit({"status": status, "body": value})
    except ValueError:
        emit({"status": status, "content_type": headers.get("Content-Type"), "body": text[:4000]})
    return EXIT_OK if status < 400 else EXIT_FAIL


def cmd_ws(m, args):
    message = json.loads(args.message)
    if args.reply:
        emit(m.request(message.pop("tp"), message, timeout=args.timeout))
        return EXIT_OK
    m.status()
    m.send(message)
    m.pump(args.timeout)
    emit({"sent": message, "events": m.events, "status": summarize_status(decode_status(m.raw_status))})
    return EXIT_OK


def ota_info(m, accept=lambda info: True, timeout=None):
    """Ask for the module's res:ota-settings (versions, what it can do) and return the first one that `accept` takes."""
    m.send({"tp": "req:ota-settings"})
    deadline = time.monotonic() + (timeout or m.timeout)
    while (remaining := deadline - time.monotonic()) > 0:
        message = m.receive(remaining)
        if message and message.get("tp") == "res:ota-settings" and "displayVersion" in message and accept(message):
            return message
    raise GmError("the module sent no matching res:ota-settings in time")


def versions(info):
    return {"module": info.get("displayVersion"), "controller": info.get("controllerVersion")}


def runs(info, tag):
    """Whether both boards report the build `tag`."""
    return info.get("displayVersion") == tag and info.get("controllerVersion") == tag[:CONTROLLER_VERSION_CHARS]


def _in_use(status):
    process = status.get("process")
    return bool(process and process.get("active"))


class StandbyHold:
    """Whether the Standby that `update` set is still its own. It is shown every status the module sends.

    A mode change that this command did not ask for ends the hold for good: no more Standby, nothing restored. The one
    exception is the module's startup mode, which it applies once after its restart: `update` undoes that. While that
    switch has not been seen, the Standby in force may be someone else's: a person's Standby makes the module drop it.
    Not visible at all: a Standby chosen while the machine already shows Standby, which changes nothing the module says.
    """

    def __init__(self):
        self.mode = "standby"  # what the machine showed last
        self.due = None  # the startup mode that the module has yet to apply
        self.undo = False  # that mode shows now, and is this command's to undo
        self.asked = False  # this command has sent the Standby that undoes it
        self.lost = None  # why the machine is no longer this command's

    def expect_restart(self, startup_mode):
        if startup_mode and startup_mode != "standby":
            self.due = startup_mode

    def observe(self, status):
        mode = status.get("mode")
        # Not ready: a restart or a lost link, in which the module takes no mode from anyone.
        if status.get("state") != "ready" or mode == self.mode:
            return
        self.mode = mode
        if self.lost:
            return
        if mode == "standby":
            if self.undo and not self.asked:
                self._lose("it went to Standby before this command sent it there")
            self.undo = False
        elif mode == self.due:
            self.due, self.undo, self.asked = None, True, False
        else:
            self._lose(f"it was switched to {mode}")

    def _lose(self, why):
        self.lost, self.undo = why, False
        print(f"gm.py: {why}: no longer holding Standby", file=sys.stderr, flush=True)

    def why_not_restore(self):
        if self.lost:
            return self.lost
        if self.due:
            return f"the module did not switch to its startup mode ({self.due}), so someone may have chosen Standby"
        return None


def _standby_for_update(m):
    """Return the mode the machine was in, and leave it idle in Standby. Refuse when it is doing something."""
    status = m.status()
    if _in_use(status):
        raise GmError("a process is running: not updating")
    if status.get("state") in ("starting", "updating", "autotuning"):
        raise GmError(f"the machine is {status.get('state')}: not updating")
    previous = status.get("mode")
    if previous != "standby":
        set_mode(m, "standby")
    return previous


def _still_idle_in_standby(m):
    """Whether the machine is as this command left it. Anything else is another client's, or someone at the machine's."""
    m.pump(0.6)  # one status interval, so that a process started a moment ago shows
    status = m.status()
    return status.get("mode") == "standby" and not _in_use(status)


def _restore_mode(m, previous, hold):
    """Back to Brew, only while the Standby in force is this command's. Steam, water and grind come back as Brew."""
    if previous == "standby":
        return
    idle = _still_idle_in_standby(m)
    why = hold.why_not_restore() or (None if idle else "it is no longer idle in Standby")
    m.watch = None  # what follows is this command's own change, and its last
    if why:
        print(f"gm.py: not switching back to brew, leaving the machine as it is: {why}", file=sys.stderr)
    else:
        set_mode(m, "brew")


def _undo_startup_mode(m, hold):
    """Back to Standby from the module's startup mode, the only mode change that `update` undoes."""
    if not hold.undo:
        return
    m.pump(0.6)  # one status interval: someone's own Standby may be on its way
    status = m.status()
    if hold.undo and status.get("state") == "ready" and not _in_use(status):
        hold.asked = True
        set_mode(m, "standby")


def _listen(m, seconds):
    """Wait while hearing the module out: a mode changed and changed back would not show afterwards.

    Returns whether the connection was lost, which is how a restart shows."""
    end = time.monotonic() + seconds
    try:
        m.pump(seconds)
    except GmError:
        time.sleep(max(0.0, end - time.monotonic()))  # it is restarting
        return True
    return False


def _follow_install(m, rid, start_timeout, deadline):
    """Follow evt:ota-progress until the module says it is done, goes quiet or drops the connection for its restart."""
    started = False
    last = time.monotonic()
    shown = None
    while time.monotonic() < deadline:
        try:
            message = m.receive(1.0)
        except GmError:
            if started:
                return
            raise
        # A refusal carries its request's id: another client's, even for the same tag, does not end this install.
        if message and message.get("tp") == "evt:ota-refused" and message.get("rid") == rid:
            # A refusal of an install by tag names the tag; one of the offered update (--latest) names the component.
            what = message.get("tag") or f"the {message.get('cp') or 'offered'} update"
            raise GmError(f"the module refused to install {what}: {message.get('reason')}")
        if message and message.get("tp") == "evt:ota-progress":
            phase = message.get("phase")
            if phase == OTA_PHASE_FAILED:
                raise GmError("the install failed; the module keeps the build it had")
            started, last = True, time.monotonic()
            if phase == OTA_PHASE_FINISHED:
                return
            step = (message.get("progress") or 0) // 10
            if step != shown:
                shown = step
                print(f"{now_stamp()} installing: {message.get('progress', 0)}%", file=sys.stderr, flush=True)
        quiet = time.monotonic() - last
        if not started and quiet > start_timeout:
            raise GmError(f"the module did not start the install within {start_timeout:.0f} s")
        if started and quiet > 60:
            return  # it restarted without saying so; the versions will tell
    raise GmError("the install did not finish in time")


def _wait_for_build(m, wanted, label, deadline, hold):
    """Wait through the restart until `wanted(info, restarted)` holds. `restarted`: the connection was lost since the
    install, which is the only sign of a restart when the build keeps its version. The module updates the controller
    only in Standby."""
    seen = None
    restarted = False
    while time.monotonic() < deadline:
        restarted |= _listen(m, UPDATE_POLL_S)
        try:
            m.reset()
            info = ota_info(m)
            seen = versions(info)
            status = m.status()
            _undo_startup_mode(m, hold)
            if status.get("state") == "ready" and wanted(info, restarted):
                return info
        except GmError as e:
            # Only a connection that is lost or refused is a restart: an answer that is slow is not.
            restarted |= e.status == EXIT_UNREACHABLE
            continue  # still restarting
    hint = (f"The module updates the controller only in Standby, and gm.py no longer holds it: {hold.lost}."
            if hold.lost else "The machine may have gone to its startup mode.")
    last = seen or "no answer from the module"
    raise GmError(f"not running {label} on both boards in time; last seen: {last}. {hint}")


def _stay_in_standby(m, seconds, hold):
    """The module applies its startup mode once its controller check ends, which can be just after the versions match."""
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        m.pump(1.0)
        _undo_startup_mode(m, hold)


def cmd_update(m, args):
    if args.tag and args.latest:
        raise GmError("name a release tag, or give --latest, not both")
    before = ota_info(m)
    if not args.tag and not args.latest:
        emit({**versions(before), "installs_by_tag": bool(before.get("installTag")),
              "latest_release": before.get("latestVersion"), "update_offered": before.get("displayUpdateAvailable")})
        return EXIT_OK
    if args.tag:
        if not RELEASE_TAG.fullmatch(args.tag):
            raise GmError(f"{args.tag!r} is not a tag the module installs: letters, digits, '.', '_' and '-', at most 32")
        if not before.get("installTag"):
            raise GmError(f"the module's firmware ({before.get('displayVersion')}) cannot install a release by tag: "
                          "publish a release and use --latest, or flash it over USB")
        if VERSION_TAG.fullmatch(args.tag) and runs(before, args.tag):
            emit({"installed": args.tag, "changed": False, **versions(before)})
            return EXIT_OK

    # Read before anything changes. The answer also holds passwords: only this key is kept, and nothing is printed.
    # A module that does not say is taken to apply Brew: that is the mode that has to be undone and cannot be mistaken.
    startup_mode = m.http_json("GET", "/api/settings").get("startupMode", "brew")
    previous = _standby_for_update(m)
    hold = StandbyHold()
    m.watch = hold.observe
    request = {"tp": "req:ota-start", "cp": "display", "rid": uuid.uuid4().hex[:12]}
    try:
        if args.tag:
            request["tag"] = args.tag
            # A tag that is no version, such as "nightly": see what the build reports, as for --latest.
            target = args.tag if VERSION_TAG.fullmatch(args.tag) else None
        else:
            # Sending a channel makes the module look now, not within 30 minutes. It is "latest", where releases are.
            m.send({"tp": "req:ota-settings", "update": True, "channel": "latest"})
            try:
                offer = ota_info(m, lambda info: info.get("displayUpdateAvailable"), timeout=args.check_timeout)
            except GmError:
                raise GmError(f"the module offers no update over {before.get('displayVersion')}") from None
            target = None  # what the module offered may be older than what its check now finds: see what it comes up with
        deadline = time.monotonic() + args.wait
        # The module's own Update, which --latest presses, checks nothing: look once more right before asking.
        if not _still_idle_in_standby(m) or hold.lost:
            raise GmError("the machine was taken over meanwhile: not updating")
        m.send(request)
        _follow_install(m, request["rid"], args.start_timeout, deadline)
    except GmError:
        try:
            _restore_mode(m, previous, hold)  # nothing was installed, so leave the machine as it was
        except GmError as e:
            print(f"gm.py: and the mode was not restored: {e}", file=sys.stderr)
        raise
    hold.expect_restart(startup_mode)

    def arrived(info, restarted):
        if target:
            return runs(info, target)
        new = info.get("displayVersion")
        # A tag that is no version, such as "nightly", can give the build that already runs: the restart shows it.
        # A rollback to the old build looks the same: the report says so.
        return (new != before.get("displayVersion") or (restarted and args.tag)) and runs(info, new)

    installed = _wait_for_build(m, arrived, target or args.tag or "the new release", deadline, hold)["displayVersion"]
    _stay_in_standby(m, args.settle, hold)
    # The controller can go back to its old build during the trial: report only what runs now.
    settled = ota_info(m)
    if not runs(settled, installed):
        left = f"Left as it is: {hold.lost}." if hold.lost else "Left in Standby."
        raise GmError(f"{installed} no longer runs on both boards: {versions(settled)}. {left}")
    _restore_mode(m, previous, hold)
    changed = versions(settled) != versions(before)  # the controller alone can change too
    note = {} if changed else {"note": "same version as before: a reinstall and a rollback of a failed install look alike"}
    emit({"installed": installed, "changed": changed, **versions(settled), "mode": decode_status(m.raw_status).get("mode"),
          "mode_before": previous, **note})
    return EXIT_OK


# ---------------------------------------------------------------------------------------------------------------------
# The display's screen (GM_REMOTE_SCREEN builds, fork/display/RemoteScreen.h)
# ---------------------------------------------------------------------------------------------------------------------

# Where a firmware image holds the hash of its ELF file (esp_app_desc_t.app_elf_sha256), which /api/display/info reports.
IMAGE_ELF_SHA_AT, IMAGE_APP_MAGIC_AT, IMAGE_APP_MAGIC = 176, 32, 0xABCD5432


def image_elf_sha(path):
    """The hash that tells one firmware image from another with the same version text."""
    with open(path, "rb") as f:
        head = f.read(IMAGE_ELF_SHA_AT + 32)
    if len(head) < IMAGE_ELF_SHA_AT + 32 or struct.unpack_from("<I", head, IMAGE_APP_MAGIC_AT)[0] != IMAGE_APP_MAGIC:
        raise GmError(f"{path} is not an ESP32 application image (firmware.bin)")
    return head[IMAGE_ELF_SHA_AT:].hex()


NO_SCREEN = "this build does not give out its screen: it needs GM_REMOTE_SCREEN (the wide display, the simulator)"
NO_TOUCH = "this build takes no remote touch: it needs GM_REMOTE_TOUCH (env display-wide-191-touch, the simulator)"


def display_call(m, method, path, missing, timeout=None):
    """A call of the display's screen. A build without the route answers 404, or 200 with the web UI's page in its place."""
    status, headers, body = m.http(method, path, timeout=timeout)
    if status == 404 or (status == 200 and "html" in (headers.get("Content-Type") or "")):
        raise GmError(missing)
    return status, headers, body


def display_json(m, method, path, missing):
    status, _headers, body = display_call(m, method, path, missing)
    if status != 200:
        raise GmError(f"{method} {path} answered {status}: {body.decode(errors='replace').strip()}")
    try:
        return json.loads(body)
    except ValueError:
        raise GmError(missing) from None


def mark_shown(objects):
    """Set "shown" on every object: False when it is off the panel or something drawn later covers its middle.

    The list is in drawing order, and an object off the panel has no width or no height left.
    """
    for index, item in enumerate(objects):
        x, y = item["x"] + item["w"] // 2, item["y"] + item["h"] // 2
        item["shown"] = item["w"] > 0 and item["h"] > 0 and not any(o.get("covers") and o["x"] <= x < o["x"] + o["w"] and o["y"] <= y < o["y"] + o["h"]
                                for o in objects[index + 1:])
    return objects


def screen_capture(m, picture=False, timeout=5.0):
    """Take the display's next frame. Returns (what it shows, its BMP or None); the texts and the picture are one frame."""
    frame = display_json(m, "POST", "/api/display/capture", NO_SCREEN)["id"]
    deadline = time.monotonic() + timeout
    while True:
        status, headers, body = m.http("GET", f"/api/display/ui?id={frame}")
        if status == 200:
            break
        if status != 202 or time.monotonic() > deadline:
            raise GmError(f"no frame {frame} from the display: {status} {body.decode(errors='replace').strip()}")
        time.sleep(0.05)
    ui = json.loads(body)
    ui["drawn"] = headers.get("X-Frame-Drawn") == "1"
    mark_shown(ui["objects"])
    bmp = None
    if picture:
        status, _headers, bmp = m.http("GET", f"/api/display/screenshot?id={frame}", timeout=30)
        if status != 200:
            raise GmError(f"no picture of frame {frame}: {status} {bmp.decode(errors='replace').strip()}")
    return ui, bmp


def screen_texts(ui, hidden=False):
    """The texts on the screen, top to bottom and left to right; with `hidden`, also those under another screen."""
    labels = [o for o in ui["objects"] if o["type"] == "label" and o.get("text") and (hidden or o["shown"])]
    return sorted(labels, key=lambda o: (o["y"], o["x"]))


def screen_find(ui, text, exact=False):
    """The shown texts that are `text`, or without `exact` contain it, whatever the case."""
    wanted = text.casefold()
    return [o for o in screen_texts(ui)
            if (o["text"].casefold() == wanted if exact else wanted in o["text"].casefold())]


def screen_press_point(ui, label):
    """Where to press for a text: on it when a button lies under it, else on the button it names.

    A button's name can stand beside it (a drink's name under its picture). Then the button is the largest object that
    answers a press among those drawn in the text's group and above or below it, or failing that left or right of it.
    """
    objects = ui["objects"]
    x, y = label["x"] + label["w"] // 2, label["y"] + label["h"] // 2
    half = ui["width"] * ui["height"] // 2  # larger is a whole screen that takes swipes, not a button

    def button(o):
        return o.get("press") and o["shown"] and o["w"] * o["h"] < half

    if any(button(o) and o["x"] <= x < o["x"] + o["w"] and o["y"] <= y < o["y"] + o["h"] for o in objects):
        return x, y
    at = next(i for i, o in enumerate(objects) if o is label)
    first = at
    while first > 0 and objects[first - 1]["d"] >= label["d"]:
        first -= 1
    last = at
    while last + 1 < len(objects) and objects[last + 1]["d"] >= label["d"]:
        last += 1
    group = [o for o in objects[first:last + 1] if o["d"] == label["d"] and button(o)]
    for beside in (lambda o: o["x"] <= x < o["x"] + o["w"], lambda o: o["y"] <= y < o["y"] + o["h"]):
        found = [o for o in group if beside(o)]
        if found:
            target = max(found, key=lambda o: o["w"] * o["h"])
            return target["x"] + target["w"] // 2, target["y"] + target["h"] // 2
    return x, y


def screen_wait_text(m, text, gone=False, timeout=10.0, exact=False):
    """Wait until `text` shows (or, with `gone`, no longer does). Returns the frame, or None on timeout."""
    deadline = time.monotonic() + timeout
    while True:
        ui, _bmp = screen_capture(m)
        if bool(screen_find(ui, text, exact)) != gone:
            return ui
        if time.monotonic() > deadline:
            return None
        time.sleep(0.2)


def screen_record(m, seconds, action=None):
    """Record what every frame shows for `seconds`, running `action()` once it has begun.

    Returns the frames that differ from the one before, oldest first, each as screen_capture() gives one, with "ms". The
    first is what showed at the start. So a screen that was there for one frame is in the list, unless the display stopped
    before it: a recording ends after 64 frames or 512 KB.
    """
    if action is not None and seconds < 0.5:
        raise GmError("a recording with an action takes at least 0.5 s: the action starts 0.1 s after it")
    status, _headers, body = display_call(m, "POST", f"/api/display/record?ms={int(seconds * 1000)}", NO_SCREEN)
    if status != 200 or body.strip() != b"ok":
        raise GmError(f"POST /api/display/record answered {status}: {body[:200].decode(errors='replace').strip()}")
    time.sleep(0.1)  # its first frame is taken
    if action is not None:
        action()
    deadline = time.monotonic() + seconds + 5
    while True:
        record = display_json(m, "GET", "/api/display/record", NO_SCREEN)
        if not record["recording"]:
            break
        if time.monotonic() > deadline:
            raise GmError("the display's recording did not end")
        time.sleep(0.2)
    for frame in record["frames"]:
        mark_shown(frame["objects"])
    return record["frames"]


def screen_tap(m, x, y, tox=None, toy=None, ms=None):
    query = {"x": x, "y": y}
    if tox is not None:
        query.update(tox=tox, toy=toy)
    if ms:
        query["ms"] = ms
    status, _headers, body = display_call(m, "POST", "/api/display/tap?" + urllib.parse.urlencode(query), NO_TOUCH)
    if status != 200 or body.strip() != b"ok":
        raise GmError(f"the tap answered {status}: {body[:200].decode(errors='replace').strip()}")


def save_picture(bmp, path):
    if path.lower().endswith(".bmp"):
        with open(path, "wb") as f:
            f.write(bmp)
        return
    try:
        import io

        from PIL import Image
    except ImportError:
        raise GmError("another format than .bmp needs Pillow: python -m pip install --user pillow") from None
    Image.open(io.BytesIO(bmp)).convert("RGB").save(path)


def cmd_display(m, args):
    if args.action == "info":
        info = display_json(m, "GET", "/api/display/info", NO_SCREEN)
        if args.image:
            info["image"] = image_elf_sha(args.image)
            info["runs_image"] = bool(info.get("elfSha256")) and info["image"].startswith(info["elfSha256"])
        emit(info)
        return EXIT_OK if not args.image or info["runs_image"] else EXIT_FAIL
    if args.action == "ui":
        ui, _bmp = screen_capture(m)
        emit(ui if args.all else [{k: o[k] for k in ("text", "x", "y", "w", "h")} for o in screen_texts(ui)])
        return EXIT_OK
    if args.action == "screenshot":
        ui, bmp = screen_capture(m, picture=True)
        save_picture(bmp, args.out)
        emit({"saved": args.out, "texts": [o["text"] for o in screen_texts(ui)]})
        return EXIT_OK
    if args.action == "wait":
        ui = screen_wait_text(m, args.text, gone=args.gone, timeout=args.timeout, exact=args.exact)
        met = ui is not None
        emit({"met": met, "texts": [o["text"] for o in screen_texts(ui or screen_capture(m)[0])]})
        return EXIT_OK if met else EXIT_FAIL
    if args.action == "record":
        action = None
        if args.tap_text is not None:
            ui, _bmp = screen_capture(m)
            found = screen_find(ui, args.tap_text)
            if len(found) != 1:
                raise GmError(f"{len(found)} texts on the screen match {args.tap_text!r}")
            point = screen_press_point(ui, found[0])
            action = lambda: screen_tap(m, *point)  # noqa: E731
        frames = screen_record(m, args.seconds, action)
        emit([{"ms": f["ms"] - frames[0]["ms"], "texts": [o["text"] for o in screen_texts(f)]} for f in frames])
        return EXIT_OK
    if args.action == "tap":
        if args.text is not None:
            ui, _bmp = screen_capture(m)
            found = screen_find(ui, args.text, args.exact)
            if len(found) != 1:
                raise GmError(f"{len(found)} texts on the screen match {args.text!r}: "
                              f"{[o['text'] for o in (found or screen_texts(ui))]}")
            x, y = screen_press_point(ui, found[0])
        elif len(args.at) == 2:
            x, y = args.at
        else:
            raise GmError("tap X Y, or tap --text TEXT")
        screen_tap(m, x, y, ms=args.ms)
        emit({"tapped": [x, y]})
        return EXIT_OK
    x, y, tox, toy = args.at  # swipe
    screen_tap(m, x, y, tox, toy, args.ms)
    emit({"swiped": [x, y, tox, toy]})
    return EXIT_OK


# ---------------------------------------------------------------------------------------------------------------------
# Command line
# ---------------------------------------------------------------------------------------------------------------------

def build_parser():
    parser = argparse.ArgumentParser(prog="gm.py", description=__doc__.split("\n\n")[0],
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--host", default=DEFAULT_HOST,
                        help="module host name, or NAME:PORT such as the simulator's 127.0.0.1:8080 "
                             "(default: %(default)s, or $GM_HOST)")
    parser.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT_S, help="network timeout in seconds")
    sub = parser.add_subparsers(dest="command", required=True, metavar="command")

    p = sub.add_parser("status", help="machine state and readings")
    p.add_argument("--all", action="store_true", help="also capabilities and rarely used fields")
    p.add_argument("--raw", action="store_true", help="the module's own short keys")
    p.add_argument("--http", action="store_true", help="only /api/status (mode and temperatures), no WebSocket")
    p.set_defaults(run=cmd_status)

    p = sub.add_parser("watch", help="one line of readings per interval")
    p.add_argument("--seconds", type=float, default=0, help="stop after this long (default: until Ctrl+C)")
    p.add_argument("--every", type=float, default=1.0, help="seconds between lines (readings update every 0.5 s)")
    p.add_argument("--jsonl", metavar="FILE", help="also append each decoded status to FILE")
    p.set_defaults(run=cmd_watch)

    p = sub.add_parser("wait", help="wait until conditions on the status hold (exit 1 on timeout)")
    p.add_argument("conditions", nargs="+", help='e.g. "temp>=92" "state==ready" "process.active==false"')
    p.add_argument("--timeout", type=float, default=600)
    p.add_argument("--verbose", "-v", action="store_true", help="print readings while waiting")
    p.add_argument("--every", type=float, default=5.0, help="seconds between --verbose lines")
    p.set_defaults(run=cmd_wait)

    p = sub.add_parser("mode", help="switch mode (heats for brew, steam and water)")
    p.add_argument("mode", choices=list(MODES))
    p.set_defaults(run=cmd_mode)

    p = sub.add_parser("brew", help="start, stop or clear a brew (runs the pump)")
    p.add_argument("action", choices=["start", "stop", "clear"])
    p.add_argument("--profile", help="select this profile id first")
    p.add_argument("--max-seconds", type=float, default=120,
                   help="stop the brew after this long (default %(default)s; 0 lets the profile run on)")
    p.add_argument("--ignore-warnings", action="store_true", help="start despite error-level warnings")
    p.add_argument("--no-follow", action="store_true", help="return once the brew runs")
    p.add_argument("--quiet", "-q", action="store_true", help="no progress lines")
    p.add_argument("--save-timeout", type=float, default=15, help="seconds to wait for the shot to be saved")
    p.set_defaults(run=cmd_brew)

    p = sub.add_parser("flush", help="start or stop a flush (runs the pump)")
    p.add_argument("action", choices=["start", "stop"])
    p.set_defaults(run=cmd_flush)

    p = sub.add_parser("steam-heater", help="toggle the steam heater (dual boiler only)")
    p.set_defaults(run=cmd_simple("req:steam:toggle"))

    p = sub.add_parser("tare", help="tare the scale")
    p.set_defaults(run=cmd_simple("req:scale:tare"))

    p = sub.add_parser("temp", help="raise or lower the current mode's target temperature by 1 C per step")
    p.add_argument("direction", choices=["up", "down"])
    p.add_argument("--steps", type=int, default=1)
    p.set_defaults(run=cmd_temp)

    p = sub.add_parser("autotune", help="run the PID autotune (heats the boiler for minutes)")
    p.add_argument("--time", type=int, default=60, help="test time per sample, seconds (web UI default 60)")
    p.add_argument("--samples", type=int, default=4, help="samples (web UI default 4)")
    p.add_argument("--wattage", type=int, default=0, help="heater watts; 0 skips the feed-forward estimate")
    p.add_argument("--timeout", type=float, default=1800)
    p.add_argument("--no-follow", action="store_true")
    p.set_defaults(run=cmd_autotune)

    p = sub.add_parser("profiles", help="list profiles (id, label, utility, selected)")
    p.add_argument("--full", action="store_true", help="whole profiles, phases included")
    p.set_defaults(run=cmd_profiles)

    p = sub.add_parser("profile", help="show, select, save, delete, favorite or unfavorite one profile")
    p.add_argument("action", choices=["show", "select", "save", "delete", "favorite", "unfavorite"])
    p.add_argument("target", help="profile id, or a JSON file for save")
    p.set_defaults(run=cmd_profile)

    p = sub.add_parser("shots", help="recent shots from the history index, newest first")
    p.add_argument("--limit", type=int, default=8, help="1 to 50 (default 8)")
    p.add_argument("--all", action="store_true", help="the whole index")
    p.add_argument("--deleted", action="store_true", help="include deleted shots")
    p.set_defaults(run=cmd_shots)

    p = sub.add_parser("shot", help="one shot: summary and stats, samples, notes or delete")
    p.add_argument("id", type=int)
    p.add_argument("action", nargs="?", default="show", choices=["show", "notes", "delete"])
    p.add_argument("--samples", action="store_true", help="include every sample in the output")
    p.add_argument("--csv", metavar="FILE", help="write the samples to FILE")
    p.set_defaults(run=cmd_shot)

    p = sub.add_parser("settings", help="read /api/settings, passwords redacted")
    p.add_argument("keys", nargs="*", help="only these fields")
    p.add_argument("--show-secrets", action="store_true", help="print passwords as they are")
    p.set_defaults(run=cmd_settings)

    p = sub.add_parser("set", help="change settings fields (KEY=VALUE, KEY=@file)")
    p.add_argument("assignments", nargs="+")
    p.add_argument("--force", action="store_true", help="send keys that /api/settings does not list")
    p.add_argument("--show-secrets", action="store_true")
    p.set_defaults(run=cmd_set)

    p = sub.add_parser("log", help="the controller log held by the module (GM_REMOTE_LOG builds)")
    p.add_argument("--display", action="store_true", help="the display's own log instead (GM_DISPLAY_LOG builds)")
    p.add_argument("--all", action="store_true", help="everything that is kept, not only the newest 16 KB")
    p.add_argument("--since", type=int, help="log position to start from (printed as next= on stderr)")
    p.add_argument("--tail", type=int, help="only the last N lines of the first read")
    p.add_argument("--follow", "-f", action="store_true", help="keep printing new lines")
    p.add_argument("--seconds", type=float, default=0, help="with --follow, stop after this long")
    p.set_defaults(run=cmd_log)

    p = sub.add_parser("console", help="send characters to the controller's serial console, print the log after")
    p.add_argument("command", help="e.g. S for the status dump")
    p.add_argument("--wait", type=float, default=1.5, help="seconds to collect the answer")
    p.set_defaults(run=cmd_console)

    p = sub.add_parser("coredump", help="download the module's core dump, if any")
    p.add_argument("out", help="file to write (keep it outside the repo)")
    p.set_defaults(run=cmd_coredump)

    p = sub.add_parser("http", help="any HTTP call: METHOD PATH [-d KEY=VALUE ...]; in Git Bash write PATH as api/...")
    p.add_argument("method")
    p.add_argument("path")
    p.add_argument("-d", "--data", action="append", help="form field KEY=VALUE (KEY=@file reads a file)")
    p.add_argument("--out", help="write the body to a file")
    p.add_argument("--show-secrets", action="store_true")
    p.set_defaults(run=cmd_http)

    p = sub.add_parser("update", help="show both boards' versions, or install a release on them (restarts the module)")
    p.add_argument("tag", nargs="?", help="a release or test build of the fork, e.g. v1.10.0-g1a2b3c4, or any other release tag")
    p.add_argument("--latest", action="store_true", help="instead of a tag: the module's own Update, if it offers one")
    p.add_argument("--wait", type=float, default=600, help="seconds for the whole update (default %(default)s)")
    p.add_argument("--start-timeout", type=float, default=30, help="seconds for the module to start")
    p.add_argument("--check-timeout", type=float, default=30, help="with --latest, seconds for the module's check")
    # The new controller image runs on trial for 60 s. Returning later keeps a following install out of that window.
    p.add_argument("--settle", type=float, default=75, help="seconds to hold Standby after both boards are up")
    p.set_defaults(run=cmd_update)

    p = sub.add_parser("ws", help="send any WebSocket message (JSON with tp) and show what comes back")
    p.add_argument("message", help='e.g. \'{"tp": "req:history:notes:get", "id": "12"}\'')
    p.add_argument("--reply", action="store_true", help="wait for the res: answer with a matching rid")
    p.add_argument("--timeout", type=float, default=3.0)
    p.set_defaults(run=cmd_ws)

    p = sub.add_parser("display", help="what the display shows, and a finger on it (wide display, simulator)")
    actions = p.add_subparsers(dest="action", required=True, metavar="action")
    a = actions.add_parser("info", help="the build that runs and its slot; --image tells whether it is that firmware.bin")
    a.add_argument("--image", help="a firmware.bin: exit 1 unless the display runs exactly this image")
    a = actions.add_parser("ui", help="the texts on the screen, with where they are")
    a.add_argument("--all", action="store_true", help="every object, also what another screen covers")
    a = actions.add_parser("screenshot", help="the screen as a picture")
    a.add_argument("out", help="file to write: .bmp, or with Pillow .png")
    a = actions.add_parser("wait", help="wait until a text shows (exit 1 on timeout)")
    a.add_argument("text")
    a.add_argument("--gone", action="store_true", help="wait until it no longer shows")
    a.add_argument("--exact", action="store_true", help="the whole text, not a part of it")
    a.add_argument("--timeout", type=float, default=10.0)
    a = actions.add_parser("record", help="the texts of every frame drawn for a while: shows a screen that flashes by")
    a.add_argument("--seconds", type=float, default=3.0)
    a.add_argument("--tap-text", help="press this text once the recording runs (bench build)")
    a = actions.add_parser("tap", help="press a point or a text (bench build; presses Start like a finger)")
    a.add_argument("at", nargs="*", type=int, metavar="X Y")
    a.add_argument("--text", help="press the middle of this text")
    a.add_argument("--exact", action="store_true")
    a.add_argument("--ms", type=int, help="how long the finger stays down")
    a = actions.add_parser("swipe", help="move a finger from X Y to TOX TOY (bench build)")
    a.add_argument("at", nargs=4, type=int, metavar="N")
    a.add_argument("--ms", type=int, help="how long the swipe takes")
    p.set_defaults(run=cmd_display)

    return parser


def main(argv=None):
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
        sys.stderr.reconfigure(encoding="utf-8")
    args = build_parser().parse_args(argv)
    machine = Machine(args.host, args.timeout)
    try:
        return args.run(machine, args)
    except GmError as e:
        print(f"gm.py: {e}", file=sys.stderr)
        return e.status
    except KeyboardInterrupt:
        return EXIT_FAIL
    finally:
        machine.close()


if __name__ == "__main__":
    sys.exit(main())
