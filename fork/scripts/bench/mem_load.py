"""Load the wide display's web server and read its memory report over USB. Prints numbers only, no other log lines.

python mem_load.py <COM port> <host> <manifest.h> <out.json> [--worst]
The PC must be on the display's Wi-Fi."""
import base64, concurrent.futures as cf, http.client, json, os, re, socket, sys, threading, time
import serial

port, host, manifest, out = sys.argv[1:5]
worst = "--worst" in sys.argv
paths = re.findall(r'\{"(/[^"]+)"', open(manifest, encoding="utf-8").read())
assets = [p for p in paths if p.startswith("/assets/")]
lines, stacks, latest = [], {}, {}

ser = serial.Serial()
ser.port, ser.baudrate, ser.timeout = port, 115200, 0.2
ser.dtr = ser.rts = False
ser.open()


def reader():
    global ser
    buf = b""
    while True:
        try:
            buf += ser.read(4096)
        except Exception:
            try:
                ser.close(); time.sleep(0.5); ser.open()
            except Exception:
                pass
            continue
        *full, buf = buf.split(b"\n")
        for raw in full:
            text = raw.decode("utf-8", "replace").strip()
            if text.startswith("MEM t="):
                latest.clear()
                latest.update(re.findall(r"(\w+)=(\S+)", text)); latest["seen"] = time.time()
            elif text.startswith("MEMSTACK") and len(text.split()) >= 3:
                stacks[text.split()[1]] = int(text.split()[-1])
            elif "Rebooting" in text or "Guru Meditation" in text or "abort()" in text:
                lines.append("CRASH")


threading.Thread(target=reader, daemon=True).start()


def fetch(path):
    start = time.time()
    try:
        c = http.client.HTTPConnection(host, timeout=20)
        c.request("GET", path)
        r = c.getresponse(); n = len(r.read()); ok = r.status == 200 and n > 0
        c.close()
    except Exception:
        ok = False
    return ok, time.time() - start


def page():
    """One browser: the start page, then every asset over 6 connections."""
    start = time.time()
    with cf.ThreadPoolExecutor(6) as pool:
        results = [fetch("/")] + list(pool.map(fetch, assets))
    return time.time() - start, sum(not ok for ok, _ in results), len(results)


def pages(clients, rounds):
    got = []
    for _ in range(rounds):
        with cf.ThreadPoolExecutor(clients) as pool:
            got += list(pool.map(lambda _: page(), range(clients)))
    times = sorted(g[0] for g in got)
    return {"median_s": round(times[len(times) // 2], 2), "max_s": round(times[-1], 2), "failed_requests": sum(g[1] for g in got),
            "requests": sum(g[2] for g in got)}


def websocket():
    s = socket.create_connection((host, 80), timeout=20)
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall(f"GET /ws HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\n"
              "Sec-WebSocket-Version: 13\r\n\r\n".encode())
    ok = b" 101 " in s.recv(4096)

    def drain():
        try:
            while s.recv(4096):
                pass
        except OSError:
            pass
    threading.Thread(target=drain, daemon=True).start()
    return s, ok


def measured(name, run):
    ser.write(b"r"); time.sleep(2)
    data = run() or {}
    time.sleep(2.5)
    data.update({k: latest.get(k) for k in ("tx", "free", "largest", "min", "minlargest", "sent", "refused", "failed")})
    data["name"] = name
    print(json.dumps(data), flush=True)
    results.append(data)


def restart(key, tx):
    ser.write(key); time.sleep(4)
    end = time.time() + 180
    while time.time() < end:  # the PC has to find the display's Wi-Fi again
        if latest.get("tx") == tx and time.time() - latest.get("seen", 0) < 3 and fetch("/")[0]:
            time.sleep(10)
            return
        time.sleep(1)
    sys.exit("The display did not come back on Wi-Fi")


results = []
if worst:
    def heavy():
        sockets = [websocket() for _ in range(4)]
        c = http.client.HTTPConnection(host, timeout=20); c.request("POST", "/api/scales/scan"); c.getresponse().read(); c.close()
        data = pages(4, 3)
        data["websockets_ok"] = sum(ok for _, ok in sockets)
        for s, _ in sockets:
            s.close()
        return data
    measured("worst case", heavy)
    ser.write(b"s"); time.sleep(2)
    print(json.dumps(stacks), flush=True)
else:
    for key, tx in ((b"3", "32"), (b"1", "16"), (b"3", "32"), (b"1", "16")):
        restart(key, tx)
        measured("idle", lambda: time.sleep(8))
        measured("1 browser", lambda: pages(1, 5))
        measured("4 browsers", lambda: pages(4, 2))
json.dump({"results": results, "stacks": stacks, "events": lines}, open(out, "w"), indent=1)
print("crashes seen:", len(lines))
