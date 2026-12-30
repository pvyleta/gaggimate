"""Measurement branch only: load the wide display's web page under the four memory settings of BenchMem.cpp, over Wi-Fi.

python buffers_load.py <host> <web_ui_manifest.h> <out.json> [order, default ABCDABCD]

Per setting: a display restart, 10 pages by one browser, 5 rounds of two browsers at once, then 30 downloads of the file
nearest 56 KB, 6 at a time with a 10 s limit. A setting that takes the display down is noted, and the next one runs once it
answers again. Without an answer for 5 minutes, it stops."""
import concurrent.futures as cf
import http.client
import json
import re
import statistics
import sys
import time

host, manifest, out = sys.argv[1:4]
order = sys.argv[4] if len(sys.argv) > 4 else "ABCDABCD"
files = [(p, int(n)) for p, n in re.findall(r'\{"(/[^"]+)", \d+u, (\d+)u', open(manifest, encoding="utf-8").read())]
assets = [f for f in files if f[0].startswith("/assets/")]
big = min(assets, key=lambda f: abs(f[1] - 56 * 1024))


def call(method, path, timeout=10):
    c = http.client.HTTPConnection(host, timeout=timeout)
    try:
        c.request(method, path)
        r = c.getresponse()
        return r.status, r.read()
    finally:
        c.close()


def retry(method, path):
    for attempt in range(6):
        try:
            status, body = call(method, path)
            if status == 200:
                return body
        except (OSError, http.client.HTTPException):
            pass
        time.sleep(2)
    raise RuntimeError(f"{path}: no answer")


def bench():
    return json.loads(retry("GET", "/api/bench"))


def fetch(file, limit=20):
    """Whether the whole file arrived within the limit, counted over the whole download, and how long it took."""
    path, size = file
    start = time.monotonic()
    try:
        status, body = call("GET", path, limit)
        ok = status == 200 and (size is None or len(body) == size)
    except (OSError, http.client.HTTPException):
        ok = False
    took = time.monotonic() - start
    return ok and took <= limit, took


def page(_=None):
    """One browser: the start page, then every asset over 6 connections."""
    start = time.monotonic()
    with cf.ThreadPoolExecutor(6) as pool:
        got = [fetch(("/", None))] + list(pool.map(fetch, assets))
    return time.monotonic() - start, sum(not ok for ok, _ in got), len(got)


def pages(clients, rounds):
    got = []
    for _ in range(rounds):
        with cf.ThreadPoolExecutor(clients) as pool:
            got += pool.map(page, range(clients))
    times = [g[0] for g in got]
    return {"requests": sum(g[2] for g in got), "failed": sum(g[1] for g in got),
            "median_s": round(statistics.median(times), 2), "max_s": round(max(times), 2)}


def downloads():
    with cf.ThreadPoolExecutor(6) as pool:
        got = list(pool.map(lambda _: fetch(big, 10), range(30)))
    return {"requests": 30, "failed": sum(not ok for ok, _ in got),
            "median_s": round(statistics.median(t for _, t in got), 2), "max_s": round(max(t for _, t in got), 2)}


def choose(name):
    """Restart the display into a setting and wait until it answers with it."""
    retry("POST", f"/api/bench/set?s={name}")
    time.sleep(6)
    end = time.monotonic() + 120
    while time.monotonic() < end:
        try:
            now = json.loads(call("GET", "/api/bench", 5)[1])
        except (OSError, http.client.HTTPException, ValueError):
            time.sleep(1)
            continue
        if now["setting"] == name and now["uptime_ms"] < 130000:
            time.sleep(15)  # the start's own work
            return
        if now["setting"] != name:
            raise RuntimeError(f"came back on {now['setting']}, not {name} (reset reason {now['reset_reason']})")
        time.sleep(1)
    raise RuntimeError(f"did not come back with setting {name}")


def answers_again():
    end = time.monotonic() + 300
    while time.monotonic() < end:
        try:
            return json.loads(call("GET", "/api/bench", 5)[1])
        except (OSError, http.client.HTTPException, ValueError):
            time.sleep(2)
    raise RuntimeError("no answer for 5 minutes")


def measure(name, run):
    choose(name)
    for phase, load in (("idle", lambda: time.sleep(6)), ("1 browser", lambda: pages(1, 10)),
                        ("2 browsers", lambda: pages(2, 5)), ("downloads", downloads)):
        before = bench()
        retry("POST", "/api/bench/reset")
        data = load() or {}
        run[phase] = data  # the counts stay if the display does not answer below
        try:
            after = bench()
        except RuntimeError:
            after = answers_again()
            data["silent_after"] = True
        data.update(after)
        print(name, phase, json.dumps(data), flush=True)
        if after["uptime_ms"] < before["uptime_ms"]:
            raise RuntimeError(f"the display restarted during {phase}: reason {after['reset_reason']}")


def main():
    results = {"big_file_bytes": big[1], "page_requests": len(assets) + 1, "runs": []}
    try:
        for name in order:
            run = {"setting": name}
            results["runs"].append(run)
            try:
                measure(name, run)
            except RuntimeError as problem:
                run["problem"] = str(problem)
                print(name, "PROBLEM:", problem, flush=True)
                answers_again()
    except RuntimeError as problem:
        results["stopped"] = str(problem)
        print("STOPPED:", problem)
    finally:
        with open(out, "w", encoding="utf-8") as f:
            json.dump(results, f, indent=1)
    return 1 if "stopped" in results else 0


if __name__ == "__main__":
    sys.exit(main())
