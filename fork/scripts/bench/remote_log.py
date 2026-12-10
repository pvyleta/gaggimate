"""Keep reading the STM32 controller's log over Wi-Fi, through the module (SQ-03), into a file, and pass commands to it.

The Wi-Fi twin of stm32_log.py: no cable, no COM port. The module receives the controller's log over J1 and serves it at
/api/controller/log; this reader polls it with since=<X-Log-Next> and appends each line with the PC's wall-clock time.
Lines starting [module] come from the module (link up/down, missing frames). Needs both boards built with -DGM_REMOTE_LOG.

Commands work as in stm32_log.py: write the characters to `<logfile>.cmd` (for example `printf S > t12.log.cmd` for the
status dump); the reader posts them to /api/controller/console once and deletes the file.

Usage: python fork/scripts/bench/remote_log.py <logfile> [host]     (host defaults to gaggimate.local)
"""
import datetime
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

POLL_S = 0.5
RETRY_S = 2.0
TIMEOUT_S = 5.0


def stamp():
    return datetime.datetime.now().strftime("%H:%M:%S.%f")[:-3]


def fetch(base, since):
    url = f"{base}/api/controller/log?since={since}"
    with urllib.request.urlopen(url, timeout=TIMEOUT_S) as r:
        body = r.read().decode("utf-8", errors="replace")
        return body, int(r.headers["X-Log-Start"]), int(r.headers["X-Log-Next"]), r.headers.get("X-Log-Link", "?")


def send(base, cmd):
    data = urllib.parse.urlencode({"cmd": cmd}).encode()
    req = urllib.request.Request(f"{base}/api/controller/console", data=data, method="POST")
    try:
        with urllib.request.urlopen(req, timeout=TIMEOUT_S) as r:
            return r.status, r.read().decode(errors="replace").strip()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode(errors="replace").strip()


def main(path, host):
    base = f"http://{host}"
    cmd_path = path + ".cmd"
    out = open(path, "a", encoding="utf-8", buffering=1)
    out.write(f"{stamp()} ## remote reader started, {base}\n")
    since = 0  # first poll: everything the module still holds
    partial = ""
    resync = False  # after a gap the text starts mid-line: drop up to the first newline
    link = None
    reachable = None
    while True:
        if os.path.exists(cmd_path):
            with open(cmd_path, "r", encoding="utf-8", errors="replace") as f:
                cmd = f.read()
            os.remove(cmd_path)
            try:
                status, text = send(base, cmd)
                out.write(f"{stamp()} ## sent {cmd!r}: {status} {text}\n")
            except OSError as e:
                out.write(f"{stamp()} ## could not send {cmd!r}: {e}\n")
        try:
            body, start, nxt, state = fetch(base, since)
        except (OSError, ValueError, TypeError) as e:
            if reachable is not False:
                out.write(f"{stamp()} ## module unreachable: {e}\n")
                reachable = False
            time.sleep(RETRY_S)
            continue
        if reachable is not True:
            out.write(f"{stamp()} ## module answers\n")
            reachable = True
        if state != link:
            out.write(f"{stamp()} ## controller link {state}\n")
            link = state
        if start > since and since == 0:
            out.write(f"{stamp()} ## the module holds the log from byte {start} on (older bytes overwritten)\n")
            resync = True
        elif start > since:
            out.write(f"{stamp()} ## {start - since} bytes missed (overwritten before this read, or the module restarted)\n")
            partial = ""
            resync = True
        elif start < since:
            out.write(f"{stamp()} ## module restarted, reading its log from the start\n")
            partial = ""
            resync = start > 0
        since = nxt
        text = partial + body
        if resync:
            cut = text.find("\n")
            if cut < 0:
                text = ""  # still inside the cut line
            else:
                text = text[cut + 1:]
                resync = False
        lines = text.split("\n")
        partial = lines.pop()  # no newline yet: wait for the rest
        for line in lines:
            out.write(f"{stamp()} {line.rstrip(chr(13))}\n")
        if not body:
            time.sleep(POLL_S)


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2] if len(sys.argv) == 3 else "gaggimate.local")
