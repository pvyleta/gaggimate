"""A client for the simulator's HTTP API and /ws WebSocket, used the way the web UI uses them."""

import json
import struct
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid

import websocket

MODES = {"standby": 0, "brew": 1, "steam": 2, "water": 3, "grind": 4}


def process_active(status):
    return bool((status.get("process") or {}).get("a"))


class SimClient:
    def __init__(self, host, timeout=10):
        self.base = f"http://{host}"
        self.timeout = timeout
        self.ws = websocket.create_connection(f"ws://{host}/ws", timeout=timeout)
        # evt:status arrives in two halves, the slow state and the fast readings; merged as the web UI merges them.
        self.status = {}
        self.events = []  # every other message, oldest first

    def close(self):
        self.ws.close()

    def http(self, method, path, form=None):
        """(status code, body bytes) of one request; form is sent url-encoded."""
        data = urllib.parse.urlencode(form).encode() if form is not None else None
        request = urllib.request.Request(self.base + path, data=data, method=method)
        try:
            with urllib.request.urlopen(request, timeout=self.timeout) as response:
                return response.status, response.read()
        except urllib.error.HTTPError as e:
            with e:
                return e.code, e.read()

    def get_json(self, path):
        code, body = self.http("GET", path)
        assert code == 200, f"GET {path}: {code} {body[:200]!r}"
        return json.loads(body)

    def send(self, message):
        self.ws.send(json.dumps(message))

    def receive(self, timeout):
        """The next message, or None if none came within timeout seconds."""
        self.ws.settimeout(max(timeout, 0.01))
        try:
            message = json.loads(self.ws.recv())
        except websocket.WebSocketTimeoutException:
            return None
        if message.get("tp") == "evt:status":
            self.status.update(message)
        else:
            self.events.append(message)
        return message

    def pump(self, seconds):
        """Keep reading messages for this long."""
        deadline = time.monotonic() + seconds
        while (remaining := deadline - time.monotonic()) > 0:
            self.receive(remaining)

    def request(self, tp, timeout=None, **fields):
        """Send a request with a request id and return the response that carries it."""
        rid = uuid.uuid4().hex[:12]
        self.send({**fields, "tp": tp, "rid": rid})
        deadline = time.monotonic() + (timeout or self.timeout)
        while (remaining := deadline - time.monotonic()) > 0:
            message = self.receive(remaining)
            if message and message.get("rid") == rid:
                self.events.remove(message)
                return message
        raise AssertionError(f"no response to {tp} within {timeout or self.timeout} s")

    def full_status(self):
        """The merged status, once both of its halves have arrived."""
        deadline = time.monotonic() + self.timeout
        while not ("m" in self.status and "ct" in self.status):
            remaining = deadline - time.monotonic()
            assert remaining > 0, f"no full evt:status within {self.timeout} s"
            self.receive(remaining)
        return self.status

    def wait_until(self, predicate, timeout, what):
        """The status once predicate(status) holds; fails the test after timeout seconds."""
        deadline = time.monotonic() + timeout
        status = self.full_status()
        while not predicate(status):
            remaining = deadline - time.monotonic()
            assert remaining > 0, f"{what}: not within {timeout} s; status {status}"
            self.receive(min(remaining, 1.0))
        return status

    def wait_for_event(self, tp, timeout, match=lambda event: True):
        """The first event of type tp since self.events was last cleared, waiting for it if need be."""
        deadline = time.monotonic() + timeout
        while True:
            for event in self.events:
                if event.get("tp") == tp and match(event):
                    return event
            remaining = deadline - time.monotonic()
            assert remaining > 0, f"no {tp} within {timeout} s"
            self.receive(min(remaining, 0.5))

    def set_mode(self, name):
        if self.full_status()["m"] != MODES[name]:
            self.send({"tp": "req:change-mode", "mode": MODES[name]})
        return self.wait_until(lambda s: s["m"] == MODES[name], 5, f"change to {name} mode")


# Shot history files, as src/display/models/shot_log_format.h defines them. Only the current versions are read: the
# simulator writes no other.

INDEX_HEADER = struct.Struct("<IHHII16x")
INDEX_ENTRY_SIZE = 128
SHOT_HEADER = struct.Struct("<IBBHHHIIII32s48sH")
SHOT_HEADER_SIZE = 512
SHOT_SAMPLE = struct.Struct("<IHHHHhhhhHHHHH")  # ShotLogSample, v7 and later


def parse_index(data):
    """The shot ids in index.bin or recent.bin."""
    magic, _version, entry_size, count, _next_id = INDEX_HEADER.unpack_from(data)
    assert magic == 0x58444953 and entry_size == INDEX_ENTRY_SIZE, "not a shot index"
    return [struct.unpack_from("<I", data, INDEX_HEADER.size + i * entry_size)[0] for i in range(count)]


def parse_shot(data):
    """(header, samples) of a .slog file, with temperatures in C and pressures in bar."""
    fields = SHOT_HEADER.unpack_from(data)
    magic, version, sample_size, header_size = fields[:4]
    sample_count, duration_ms = fields[7], fields[8]
    assert magic == 0x544F4853 and version >= 7, f"not a current shot file (version {version})"
    assert header_size == SHOT_HEADER_SIZE and sample_size == SHOT_SAMPLE.size, "unexpected shot file layout"
    stored = (len(data) - header_size) // sample_size
    samples = []
    for i in range(stored):
        t, tt, ct, tp, cp, *_ = SHOT_SAMPLE.unpack_from(data, header_size + i * sample_size)
        samples.append({"t": t, "target_temp": tt / 10, "temp": ct / 10, "target_pressure": tp / 10, "pressure": cp / 10})
    header = {
        "profile_id": fields[10].split(b"\0", 1)[0].decode(),
        "duration_s": duration_ms / 1000,
        # The sample count and duration are written when the shot ends.
        "complete": sample_count == stored and (len(data) - header_size) % sample_size == 0 and sample_count > 0,
    }
    return header, samples
