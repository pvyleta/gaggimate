"""SQ-07 (stage 3 trial): connect to the simulated BlackPill's J1 (USART2 on a Renode TCP socket) and report what arrives.

Usage: python j1_probe.py PORT SECONDS
Retries the connection until Renode has opened the socket, then counts bytes and 0x00-delimited frames (the J1 link frames
with COBS, so a zero byte ends a frame) for SECONDS of wall time, and prints the first few frames in hex. Sends nothing.
"""

import socket
import sys
import time


def main() -> int:
    port = int(sys.argv[1])
    seconds = float(sys.argv[2])
    deadline = time.monotonic() + 60.0
    while True:
        try:
            sock = socket.create_connection(("127.0.0.1", port), timeout=1.0)
            break
        except OSError:
            if time.monotonic() > deadline:
                print("no socket on port", port)
                return 1
            time.sleep(0.2)
    print("connected to", port)
    sock.settimeout(0.5)
    data = bytearray()
    first_byte_at = None
    start = time.monotonic()
    end = start + seconds
    while time.monotonic() < end:
        try:
            chunk = sock.recv(4096)
        except socket.timeout:
            continue
        if not chunk:
            break
        if first_byte_at is None:
            first_byte_at = time.monotonic() - start
        data += chunk
    sock.close()
    frames = [f for f in bytes(data).split(b"\x00") if f]
    print(f"bytes: {len(data)}, frames: {len(frames)}, first byte after {first_byte_at} s (wall)")
    for frame in frames[:5]:
        print(f"  {len(frame):4d} B: {frame[:24].hex(' ')}{' ...' if len(frame) > 24 else ''}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
