"""Fetch the display's own log over its USB port, for when its Wi-Fi does not work (display-log.md).

Sends the command SHOWLOG and writes the log the display keeps to a file: also what it logged before the last restart or
power-off. Opens the port with DTR and RTS released, so that it does not reset the board. Needs a GM_DISPLAY_LOG build.
Over Wi-Fi, use `gm.py log --display --all` instead.

The log holds network names and addresses: keep the file outside the repo.

Usage: python fork/scripts/bench/display_log_usb.py <port> <file>
"""
import re
import sys
import time

import serial

START = re.compile(rb"----- display log, (\d+) B -----\r?\n")
END = b"\r\n----- end of the display log -----"
WAIT_S = 5.0  # for the answer to begin, and for each next piece


def extract(data):
    """The log in what the port sent, or None while its end has not arrived."""
    start = START.search(data)
    if start is None:
        return None
    end = data.find(END, start.end())
    return None if end < 0 else data[start.end():end]


def fetch(port):
    port.write(b"SHOWLOG\n")
    data = b""
    started = False
    deadline = time.monotonic() + WAIT_S
    while time.monotonic() < deadline:
        chunk = port.read(4096)
        if not chunk:
            continue
        data += chunk
        started = started or START.search(data) is not None
        if not started:
            continue  # its ordinary lines; they do not extend the wait
        deadline = time.monotonic() + WAIT_S
        if END in data[-len(chunk) - len(END):]:
            return extract(data)
    if not started:
        sys.exit("no answer to SHOWLOG: is this the display's port, and a GM_DISPLAY_LOG build?")
    sys.exit("the display stopped before the end of its log; try again")


def main(name, path):
    port = serial.Serial()
    port.port, port.baudrate, port.timeout, port.write_timeout = name, 115200, 0.2, 5
    port.dtr, port.rts = False, False
    port.open()
    try:
        log = fetch(port)
    finally:
        port.close()
    with open(path, "wb") as out:
        out.write(log)
    print(f"{len(log)} B, {log.count(bytes([10]))} lines in {path}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
