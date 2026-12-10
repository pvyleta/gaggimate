"""Keep reading the STM32 controller's USB log (VID 0483, PID 5740) into a file, and pass commands to it.

Never stops draining the port, so the controller never drops log lines on our account (faults-and-watchdog.md section 10), and
reopens it after every reset or reflash. Each line gets the PC's wall-clock time. The controller only logs while a host
holds DTR, which this reader does.

Windows opens a COM port for one program at a time, so commands go through this reader: write the bytes to
`<logfile>.cmd` (for example `printf S > t12.log.cmd` for the status dump) and the reader sends them once and deletes
the file.

Usage: python fork/scripts/bench/stm32_log.py <logfile>
"""
import datetime
import os
import sys
import time

import serial
import serial.tools.list_ports

VID, PID = 0x0483, 0x5740


def find_port():
    for p in serial.tools.list_ports.comports():
        if p.vid == VID and p.pid == PID:
            return p.device
    return None


def stamp():
    return datetime.datetime.now().strftime("%H:%M:%S.%f")[:-3]


def main(path):
    cmd_path = path + ".cmd"
    out = open(path, "a", encoding="utf-8", buffering=1)
    out.write(f"{stamp()} ## reader started, waiting for {VID:04x}:{PID:04x}\n")
    absent_logged = False
    while True:
        dev = find_port()
        if dev is None:
            if not absent_logged:
                out.write(f"{stamp()} ## port absent\n")
                absent_logged = True
            time.sleep(0.2)
            continue
        absent_logged = False
        s = None
        try:
            s = serial.Serial(dev, 115200, timeout=0.2)
            s.dtr = True
            s.rts = True
            out.write(f"{stamp()} ## opened {dev}\n")
            buf = b""
            while True:
                if os.path.exists(cmd_path):
                    with open(cmd_path, "rb") as f:
                        cmd = f.read()
                    os.remove(cmd_path)
                    s.write(cmd)
                    out.write(f"{stamp()} ## sent {cmd!r}\n")
                chunk = s.read(4096)
                if chunk:
                    buf += chunk
                    while b"\n" in buf:
                        line, buf = buf.split(b"\n", 1)
                        out.write(stamp() + " " + line.rstrip(b"\r").decode("utf-8", "replace") + "\n")
        except (serial.SerialException, OSError) as e:
            out.write(f"{stamp()} ## port lost: {e}\n")
            if s is not None:
                try:
                    s.close()
                except Exception:
                    pass
            time.sleep(0.2)


if __name__ == "__main__":
    main(sys.argv[1])
