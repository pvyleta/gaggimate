"""Read an ESP32 dev board's USB-serial port (the headless module's CH343 port) into a file.

Opens the port with DTR and RTS released, so opening it does not reset the board. Unless `--no-reset` is given, it then
pulses RTS once (EN low with IO0 high: a normal reboot) so the boot log, which prints the Wi-Fi access point and its
password on a first start, is captured. Reopens without resetting after the port is lost. Each line gets the PC's
wall-clock time.

To hold the board in reset while the reader keeps the port (esp_hold_reset.py cannot open a port that is being read),
write `reset <seconds>` to `<logfile>.cmd`: the reader holds EN low that long, lets the board boot and deletes the file.
`reset 0` is a plain reboot. That stops the module mid-transfer, to test an interrupted update (T-32).

Usage: python fork/scripts/bench/esp_log.py <port> <logfile> [--no-reset] [--baud 115200]
"""
import argparse
import datetime
import os
import time

import serial


def stamp():
    return datetime.datetime.now().strftime("%H:%M:%S.%f")[:-3]


def read_command(path):
    """The seconds of a pending `reset <seconds>` command, or None. The file is deleted once read."""
    try:
        with open(path, encoding="utf-8") as f:
            words = f.read().split()
        os.remove(path)
    except OSError:
        return None
    if len(words) == 2 and words[0] == "reset":
        try:
            return float(words[1])
        except ValueError:
            pass
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("port")
    ap.add_argument("logfile")
    ap.add_argument("--no-reset", action="store_true")
    ap.add_argument("--baud", type=int, default=115200)
    args = ap.parse_args()

    out = open(args.logfile, "a", encoding="utf-8", buffering=1)
    reset_pending = not args.no_reset
    while True:
        try:
            s = serial.Serial()
            s.port, s.baudrate, s.timeout = args.port, args.baud, 0.2
            s.dtr, s.rts = False, False
            s.open()
            out.write(f"{stamp()} ## opened {args.port}\n")
            if reset_pending:
                s.rts = True
                time.sleep(0.1)
                s.rts = False
                out.write(f"{stamp()} ## reset pulse sent\n")
                reset_pending = False
            buf = b""
            while True:
                hold = read_command(args.logfile + ".cmd")
                if hold is not None:
                    s.rts = True
                    out.write(f"{stamp()} ## held in reset for {hold:g} s\n")
                    time.sleep(max(hold, 0.1))
                    s.rts = False
                    out.write(f"{stamp()} ## released\n")
                chunk = s.read(4096)
                if chunk:
                    buf += chunk
                    while b"\n" in buf:
                        line, buf = buf.split(b"\n", 1)
                        out.write(stamp() + " " + line.rstrip(b"\r").decode("utf-8", "replace") + "\n")
        except (serial.SerialException, OSError) as e:
            out.write(f"{stamp()} ## port lost or busy: {e}\n")
            time.sleep(1)


if __name__ == "__main__":
    main()
