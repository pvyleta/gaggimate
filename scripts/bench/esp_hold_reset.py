"""Hold an ESP32 dev board in reset through its USB-serial auto-reset circuit, then let it boot normally.

RTS asserted pulls EN low; DTR stays released so IO0 stays high and the board boots its firmware, not the ROM
downloader, on release. T-13 used this on the headless module to cut the controller link without pulling J1: the
controller must stop its outputs within 20 s of the last ping. Close any reader on the port first (one program per COM
port on Windows).

Usage: python scripts/bench/esp_hold_reset.py <port> <seconds>
"""
import datetime
import sys
import time

import serial


def stamp():
    return datetime.datetime.now().strftime("%H:%M:%S.%f")[:-3]


port, secs = sys.argv[1], float(sys.argv[2])
s = serial.Serial()
s.port, s.baudrate = port, 115200
s.dtr, s.rts = False, True
s.open()
print(stamp(), "held in reset", flush=True)
time.sleep(secs)
s.rts = False
print(stamp(), "released", flush=True)
time.sleep(0.5)
s.close()
