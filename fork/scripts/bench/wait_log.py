"""Wait until a regular expression appears in a log after a given line, then print the new lines.

For scripted bench steps: note `wc -l < log` before an action, then wait for the line that proves it happened. Exits 0
when found, 1 on timeout (and prints what arrived either way).

Usage: python fork/scripts/bench/wait_log.py <logfile> <from_line> <regex> <timeout_s>
"""
import re
import sys
import time

sys.stdout.reconfigure(encoding="utf-8", errors="replace")

path, start, pattern, timeout = sys.argv[1], int(sys.argv[2]), re.compile(sys.argv[3]), float(sys.argv[4])
deadline = time.time() + timeout
while True:
    with open(path, encoding="utf-8", errors="replace") as f:
        lines = f.readlines()[start:]
    found = any(pattern.search(line) for line in lines)
    if found or time.time() > deadline:
        sys.stdout.write("".join(lines))
        sys.exit(0 if found else 1)
    time.sleep(0.5)
