"""Page load time and processor load with malloc blocks in PSRAM from 256, 1024, 2048 or 4096 bytes on.

python extmem_load.py <COM port> <host> <web_ui_manifest.h> <out.json> [--quick]
Measurement build only. The PC must be on the display's Wi-Fi. Prints numbers only, no other log lines."""
import concurrent.futures as cf, http.client, json, re, sys, threading, time
import serial

port, host, manifest, out = sys.argv[1:5]
quick = "--quick" in sys.argv
entries = re.findall(r'\{"(/[^"]+)", \d+u, (\d+)u', open(manifest, encoding="utf-8").read())
assets = [p for p, _ in entries if p.startswith("/assets/")]
biggest = max(entries, key=lambda e: int(e[1]))
latest, cpu, copies, crashes = {}, {}, [], []
cpu_done = threading.Event()

ser = serial.Serial()
ser.port, ser.baudrate, ser.timeout = port, 115200, 0.2
ser.dtr = ser.rts = False
ser.open()


def reader():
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
                latest.clear(); latest.update(re.findall(r"(\w+)=(\S+)", text)); latest["seen"] = time.time()
            elif m := re.match(r"CPU (\d) total=(\d+) longest=(\d+)", text):
                cpu[m[1]] = {"total": int(m[2]), "longest_without_idle_ms": int(m[3]), "tasks": {}}
            elif m := re.match(r"CPUTASK (\d) (\d+) (.+)", text):
                if m[1] in cpu:
                    tasks = cpu[m[1]]["tasks"]
                    tasks[m[3]] = tasks.get(m[3], 0) + int(m[2])
            elif text == "CPUEND":
                cpu_done.set()
            elif text.startswith("COPY "):
                copies.append(text)
            elif "Guru Meditation" in text or "abort()" in text or "Task watchdog got triggered" in text:
                crashes.append({"during": current, "line": text[:80]})


current = "start"
threading.Thread(target=reader, daemon=True).start()


def send(key):
    try:
        ser.write(key)
    except Exception:
        time.sleep(2); ser.write(key)


def fetch(path):
    start = time.time()
    try:
        c = http.client.HTTPConnection(host, timeout=15)
        c.request("GET", path)
        r = c.getresponse(); n = len(r.read()); ok = r.status == 200 and n > 0
        c.close()
    except Exception:
        ok = False
    return ok, time.time() - start


def page(_=None):
    start = time.time()
    with cf.ThreadPoolExecutor(6) as pool:
        got = [fetch("/")] + list(pool.map(fetch, assets))
    return time.time() - start, sum(not ok for ok, _ in got)


def pages(clients, rounds, pause):
    got, busy = [], 0
    for _ in range(rounds):
        start = time.time()
        with cf.ThreadPoolExecutor(clients) as pool:
            got += list(pool.map(page, range(clients)))
        busy += time.time() - start
        time.sleep(pause)
        if sum(f for _, f in got) > 60:
            break  # Wi-Fi is stuck: enough seen
    return [round(t, 2) for t, _ in got], sum(f for _, f in got), busy


def big(count):
    got = [fetch(biggest[0]) for _ in range(count)]
    return [round(t, 3) for _, t in got], sum(not ok for ok, _ in got), sum(t for _, t in got)


def measured(limit, name, run):
    global current
    current = f"{limit} {name}"
    send(b"r"); time.sleep(1.5)
    begin = time.time()
    times, failed, busy = run()
    lasted = time.time() - begin
    cpu.clear(); cpu_done.clear(); send(b"p"); cpu_done.wait(5); time.sleep(1.2)
    times.sort()
    shares = {core: {"longest_without_idle_ms": c["longest_without_idle_ms"], "ticks": c["total"], "tasks": c["tasks"]}
              for core, c in cpu.items()}
    row = {"limit": limit, "name": name, "median_s": times[len(times) // 2] if times else None, "max_s": times[-1] if times else None,
           "times": times, "failed_requests": failed, "busy_s": round(busy, 1), "lasted_s": round(lasted, 1),
           "mem": {k: latest.get(k) for k in ("limit", "free", "min", "minlargest", "sent", "refused", "failed")}, "cpu": shares}
    results.append(row)
    idle = {c: round(100 * sum(n for t, n in s["tasks"].items() if t.startswith("IDLE")) / max(1, s["ticks"])) for c, s in shares.items()}
    print(limit, name, "median", row["median_s"], "max", row["max_s"], "failed", failed, "idle%", idle, "longest",
          {c: s["longest_without_idle_ms"] for c, s in shares.items()}, "min free", latest.get("min"), flush=True)
    json.dump({"results": results, "copies": copies, "crashes": crashes}, open(out, "w"), indent=1)


def restart(limit):
    global current
    current = f"{limit} restart"
    send({256: b"1", 1024: b"2", 2048: b"3", 4096: b"4"}[limit]); time.sleep(4)
    end = time.time() + 120
    while time.time() < end:
        if latest.get("limit") == str(limit) and time.time() - latest.get("seen", 0) < 3 and fetch("/")[0]:
            time.sleep(15)
            return True
        time.sleep(1)
    print(limit, "did not come back on Wi-Fi", flush=True)
    return False


results = []
order = [256, 4096] if quick else [256, 4096, 1024, 2048, 2048, 1024, 4096, 256]
for limit in order:
    if not restart(limit):
        continue
    if not copies:
        send(b"b"); time.sleep(3); print(copies, flush=True)
    measured(limit, "idle", lambda: (time.sleep(10), ([], 0, 0))[1])
    measured(limit, "one page at a time", lambda: pages(1, 3 if quick else 10, 2))
    measured(limit, "biggest file, one connection at a time", lambda: big(10 if quick else 30))
    if not quick:
        measured(limit, "two browsers", lambda: pages(2, 5, 4))
json.dump({"results": results, "copies": copies, "crashes": crashes}, open(out, "w"), indent=1)
print("restarts by themselves:", len(crashes), crashes)
