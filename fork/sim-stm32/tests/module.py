# The module's side of J1 as a stand-in that runs inside Renode, on its virtual clock (IronPython 2.7, loaded with
# `include @module.py`). It does the least a module does to keep the controller working: the link handshake, pings, and
# the few commands a test needs to make the controller heat, pump and stop. It stands in for the module's own code,
# which SQ-07 stage 5 would run and is not built. Built from lib/NanoPbComm: UartFraming.h and UartTransport.cpp
# (frames, keepalives, the link), Endpoint.cpp (frame ids, ACKs, one frame in flight, payloads of a kind coalesced) and
# proto/gaggimate.proto (the messages). The framing is j1.py's, which dma.robot checks against the bytes
# test/fork/test_frozen_link records.
#
# Like the module, it sends a keepalive every 250 ms (every 50 ms until it hears the controller), ACKs each controller
# frame that asks for one and pings every 2 s once the link is up. At link up it sends a ping, the heater gains and the
# outputs' state (boiler setpoint, valve, pump, alt relay); the controller keeps its heater off until it has gains. It
# sends the gains again every second for 8 s and the whole state once more after 5 s, as the module does (Controller.cpp,
# CONFIG_RESEND_WINDOW_MS and STATE_SETTLE_RESEND_MS): the controller's link comes up about a second before it takes
# commands (its pump counts the zero-crosses for a second in between), and it drops what arrives before. Every step runs
# on Renode's clock (ScheduleAction), so the results and a test's timeouts do not depend on how fast the PC is.
#
#   module_start 93     start it, boiler setpoint 93 C (0: heater off)
#   module_setpoint 93  a new boiler setpoint
#   module_pump 50      pump power in % (POWER mode); 0 = off
#   module_pressure 9   pump pressure target in bar (PRESSURE mode, no flow limit), as a profile's pressure phase
#   module_valve 1      open (1) or close (0) the brew valve
#   module_step 9 4.6 1.48
#                       the boiler's step response from an autotune (delay s, lag s, rise C/s), sent with the heater gains
#                       from now on, as the module does after an autotune (HeaterSettings fields 10 to 12); 0 0 0 drops it
#   module_alt 1        switch the alt relay (SSR2, PA8) on (1) or off (0): RelayControl index 1, as the display's
#                       Controller.cpp sends it (a grinder on the Grind process, for one)
#   module_pings 0      stop (0) or resume (1) the pings and every command; keepalives and ACKs go on, as from a module
#                       whose link works but whose application has stopped. Resuming sends the whole state again.
#   module_log 1        subscribe (1) to the controller's log over J1, as the module's ControllerLog does: at once, at
#                       every link up and every 10 s; 0 stops listening (the controller sends until the link drops)
#   module_status       prints what it knows
#
# It logs to Renode's log, each line ending in " t=<virtual seconds>" as run.sh's hooks do: the link going up and down,
# each ping, the controller's system info and errors, and every 5 s what the controller reports. The same lines, but the
# pings, also go to the plant's trace file (the run's controller log). With module_log 1 each line of the controller's
# log that arrives over J1 is logged too, as "controller log: <line>", to Renode's log only: the trace file already gets
# those lines from run.sh's hook as the controller writes them.

import clr
import System
from Antmicro.Renode.Logging import Logger, LogLevel
from Antmicro.Renode.Time import TimeInterval

TICK_S = 0.01
KEEPALIVE_S = 0.25  # UartTransport KEEPALIVE_INTERVAL_MS
SEARCH_S = 0.05  # KEEPALIVE_SEARCH_INTERVAL_MS, while it does not hear the controller
LINK_TIMEOUT_S = 1.0  # LINK_TIMEOUT_MS
PING_S = 2.0  # the module pings every 2 s (GmControllerHooks::slotConfirmReady())
CONFIG_RESEND_S = 1.0  # display Controller.h: CONFIG_RESEND_INTERVAL_MS
CONFIG_WINDOW_S = 8.0  # CONFIG_RESEND_WINDOW_MS
SETTLE_S = 5.0  # STATE_SETTLE_RESEND_MS
ACK_TIMEOUT_S = 0.3  # Endpoint: at least ACK_TIMEOUT_MIN_MS (150 ms); a fixed, longer one keeps this simple
MAX_RETRIES = 5  # Endpoint MAX_RETRIES
MAX_PAYLOADS = 6  # Frame.payloads max_count
REPORT_S = 5.0
# The display's default heater gains (src/display/core/constants.h DEFAULT_PID), no feedforward.
GAINS = (58.397, 1.027, 249.055, 0.0)

HEARS_PEER = 0x01
CHANNEL_PROTOCOL = 0
# The controller's log (fork/lib/gm_j1/src/UartLog.h): SUBSCRIBE [0x01] to the controller, TEXT [0x02][seq u16]
# [lost u32][whole lines] back.
CHANNEL_LOG = 2
LOG_SUBSCRIBE = 0x01
LOG_TEXT = 0x02
LOG_TEXT_HEADER = 7
SUBSCRIBE_S = 10.0  # SUBSCRIBE_INTERVAL_MS
# Payload fields (gaggimate.proto).
P_PING, P_BOILER, P_PUMP, P_RELAY, P_HEATER = 1, 2, 3, 4, 13
P_SYSTEM_INFO, P_SENSOR, P_ERROR = 20, 21, 26
# RelayControl.index (gaggimate.proto): 0 the brew valve, 1 the alt relay, which GaggiMateController::onRelayControl
# switches on a single-boiler config such as the Gaggiuino V3's (SSR2, PA8).
RELAY_VALVE, RELAY_ALT = 0, 1
ERRORS = {0: "none", 1: "send", 2: "receive", 3: "protocol", 4: "thermal runaway", 5: "ping timeout",
          6: "autotune timeout", 64: "zero-cross lost", 65: "boiler not heating", 66: "pressure sensor"}
          # 64, 65 and 66: the fork's ERROR_CODE_ZERO_CROSS (T-71), ERROR_CODE_HEATER_RISE (#352) and
          # ERROR_CODE_PRESSURE_SENSOR (T-72), GaggiMateComm.h


# --- Framing (UartFraming.h) -----------------------------------------------------------------------------------------

def _crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def _cobs(data):
    out = [0]
    code_at = 0
    code = 1
    for b in data:
        if b == 0:
            out[code_at] = code
            code_at = len(out)
            out.append(0)
            code = 1
        else:
            out.append(b)
            code += 1
            if code == 0xFF:
                out[code_at] = code
                code_at = len(out)
                out.append(0)
                code = 1
    out[code_at] = code
    return out


def _uncobs(data):
    out = []
    i = 0
    while i < len(data):
        code = data[i]
        i += 1
        if code == 0 or i + code - 1 > len(data):
            return None
        out.extend(data[i:i + code - 1])
        i += code - 1
        if code != 0xFF and i < len(data):
            out.append(0)
    return out


def _wire(body):
    crc = _crc16(body)
    return _cobs(body + [crc & 0xFF, crc >> 8]) + [0]


# --- Protocol buffers, the little of them the messages need -------------------------------------------------------------

def _varint(value):
    out = []
    while True:
        b = value & 0x7F
        value >>= 7
        if value:
            out.append(b | 0x80)
        else:
            out.append(b)
            return out


def _f_varint(field, value):
    return _varint(field << 3) + _varint(int(value))


def _f_bytes(field, data):
    return _varint((field << 3) | 2) + _varint(len(data)) + list(data)


def _relay(index, on):
    # RelayControl: index (field 1; proto3 leaves out a 0), open (field 2).
    return (_f_varint(1, index) if index else []) + _f_varint(2, 1 if on else 0)


def _f_float(field, value):
    return _varint((field << 3) | 5) + [int(b) for b in System.BitConverter.GetBytes(System.Single(value))]


def _fields(data):
    """(field, value) pairs: an int for a varint, a list of bytes for anything else; None if malformed."""
    out = []
    i = 0
    try:
        while i < len(data):
            key, i = _read_varint(data, i)
            kind = key & 7
            if kind == 0:
                value, i = _read_varint(data, i)
            elif kind == 2:
                n, i = _read_varint(data, i)
                value = data[i:i + n]
                i += n
            elif kind == 5:
                value = data[i:i + 4]
                i += 4
            elif kind == 1:
                value = data[i:i + 8]
                i += 8
            else:
                return None
            out.append((key >> 3, value))
    except IndexError:
        return None
    return out


def _read_varint(data, i):
    value = 0
    shift = 0
    while True:
        b = data[i]
        i += 1
        value |= (b & 0x7F) << shift
        shift += 7
        if not b & 0x80:
            return value, i


def _float(raw):
    return float(System.BitConverter.ToSingle(System.Array[System.Byte](raw), 0)) if len(raw) == 4 else 0.0


def _text(raw):
    return "".join(chr(b) for b in raw)


# --- The stand-in ------------------------------------------------------------------------------------------------------

class _Module(object):
    def __init__(self, machine, setpoint):
        self.machine = machine
        self.uart = machine["sysbus.usart2"]
        try:
            self.trace = machine["sysbus.gpioPortA.plant"].TraceFile
        except Exception:
            self.trace = None
        self.step = (0.0, 0.0, 0.0)  # module_step
        self.setpoint = float(setpoint)
        self.pump = 0.0
        self.pump_message = _f_float(3, 0.0)  # the PumpControl message the state sends: power 0
        self.valve = False
        self.alt = False
        self.pinging = True
        self.rx = []  # bytes from the controller, handled at the next step
        self.frame = []  # the frame being received
        self.last_rx = -1.0
        self.hearing = False
        self.peer_hears = False
        self.connected = False
        self.keepalive_due = False
        self.last_keepalive = -1.0
        self.last_ping = -1.0
        self.last_report = 0.0
        self.link_up_at = 0.0
        self.last_config = 0.0
        self.settle_due = False
        self.queue = []  # [key, payload bytes], one per kind and index, as Endpoint's coalescing queue
        self.next_id = 1
        self.in_flight = None  # [id, wire bytes, sent at, retries]
        self.last_rx_id = 0
        self.pings = 0
        self.sensor = None
        self.info = None
        self.log = False  # subscribed to the controller's log
        self.last_subscribe = -SUBSCRIBE_S
        self.log_text = ""  # the start of a line whose end is still to come
        self.on_byte = System.Action[System.Byte](self._on_byte)
        self.uart.CharReceived += self.on_byte
        self._schedule()

    # Renode calls this on its own thread as the firmware writes each byte; it only keeps the byte.
    def _on_byte(self, b):
        self.rx.append(int(b))

    def _schedule(self):
        self.machine.ScheduleAction(TimeInterval.FromSeconds(TICK_S), System.Action[TimeInterval](self._step), "j1 module")

    def _step(self, at):
        try:
            self._tick(at.TotalSeconds)
        except Exception as e:  # keep the stand-in running, and say why a step failed
            Logger.Log(LogLevel.Error, "j1 module: step failed: {0}", str(e))
        self._schedule()

    def _tick(self, now):
        # The controller's bytes since the last step (taken by count: Renode may add more meanwhile).
        n = len(self.rx)
        received = self.rx[:n]
        del self.rx[:n]
        for b in received:
            if b == 0:
                if self.frame:
                    self._on_frame(self.frame, now)
                self.frame = []
            elif len(self.frame) < 2100:
                self.frame.append(b)
        if self.hearing and now - self.last_rx > LINK_TIMEOUT_S:
            self.hearing = False
            self.peer_hears = False
        self._link(now)
        interval = KEEPALIVE_S if self.connected else SEARCH_S
        if self.keepalive_due or now - self.last_keepalive >= interval:
            self.keepalive_due = False
            self.last_keepalive = now
            self._send(_wire([HEARS_PEER if self.hearing else 0]))
        if self.connected and self.log and now - self.last_subscribe >= SUBSCRIBE_S:
            self.last_subscribe = now
            self._send(_wire([CHANNEL_LOG, LOG_SUBSCRIBE]))
        if self.connected and self.pinging:
            if now - self.last_ping >= PING_S:
                self._ping(now)
            if now - self.link_up_at <= CONFIG_WINDOW_S and now - self.last_config >= CONFIG_RESEND_S:
                self._send_gains(now)
            if self.settle_due and now - self.link_up_at >= SETTLE_S:
                self.settle_due = False
                self._send_outputs(now)
        self._pump(now)
        if self.sensor is not None and now - self.last_report >= REPORT_S:
            self.last_report = now
            self._log(now, "controller reports %.2f C (heater %.0f %%), %.2f bar, pump %.0f %%" % self.sensor)

    def _on_frame(self, encoded, now):
        body = _uncobs(encoded)
        if body is None or len(body) < 2 or (body[-2] | (body[-1] << 8)) != _crc16(body[:-2]):
            return
        body = body[:-2]
        self.last_rx = now
        if not self.hearing:
            self.hearing = True
            self.keepalive_due = True
        if len(body) <= 1:  # a keepalive: the controller's flag says whether it hears us
            self.peer_hears = len(body) == 0 or (body[0] & HEARS_PEER) != 0
            return
        self.peer_hears = True
        if body[0] == CHANNEL_PROTOCOL:
            self._on_protocol(body[1:], now)
        elif body[0] == CHANNEL_LOG and self.log:
            self._on_log(body[1:], now)

    def _on_log(self, data, now):
        if len(data) < LOG_TEXT_HEADER or data[0] != LOG_TEXT:
            return  # SUBSCRIBE and CONSOLE go the other way
        lines = (self.log_text + _text(data[LOG_TEXT_HEADER:])).split("\n")
        self.log_text = lines.pop()
        for line in lines:
            self._log(now, "controller log: " + line.rstrip("\r"), trace=False)

    def _on_protocol(self, data, now):
        fields = _fields(data)
        if fields is None:
            return
        frame_id = 0
        ack = 0
        payloads = []
        for field, value in fields:
            if field == 1:
                frame_id = value
            elif field == 2:
                ack = value
            elif field == 3:
                payloads.append(value)
        if ack and self.in_flight and ack == self.in_flight[0]:
            self.in_flight = None
        if frame_id:
            self._send(_wire([CHANNEL_PROTOCOL] + _f_varint(2, frame_id)))  # a pure ACK: id 0, ack = its id
            if frame_id <= self.last_rx_id:
                return  # a retransmit of a frame already handled
            self.last_rx_id = frame_id
        for payload in payloads:
            for field, value in _fields(payload) or []:
                self._on_payload(field, value, now)

    def _on_payload(self, field, value, now):
        if field == P_SENSOR:
            temperature = pressure = power = pump = 0.0
            for f, v in _fields(value) or []:
                if f == 1:
                    for g, w in _fields(v) or []:
                        if g == 2:
                            temperature = _float(w)
                        elif g == 3:
                            pressure = _float(w)
                        elif g == 4:
                            power = _float(w)
                elif f == 5:
                    pump = _float(v)
            self.sensor = (temperature, power, pressure, pump)
        elif field == P_ERROR:
            code = 0
            for f, v in _fields(value) or []:
                if f == 1:
                    code = v
            self._log(now, "controller error %d (%s)" % (code, ERRORS.get(code, "?")))
        elif field == P_SYSTEM_INFO:
            info = {1: "", 2: "", 4: 0}
            for f, v in _fields(value) or []:
                if f in (1, 2):
                    info[f] = _text(v)
                elif f == 4:
                    info[f] = v
            text = "controller is %s, version %s, protocol %d" % (info[1], info[2], info[4])
            if text != self.info:  # it sends its system info again after the first ping
                self.info = text
                self._log(now, text)

    def _link(self, now):
        connected = self.hearing and self.peer_hears
        if connected == self.connected:
            return
        self.connected = connected
        # Endpoint starts each link afresh: nothing in flight, the frame ids from 1, the old queue gone.
        self.in_flight = None
        self.queue = []
        self.last_rx_id = 0
        self.next_id = 1
        self.last_subscribe = -SUBSCRIBE_S  # a controller that restarted needs a new SUBSCRIBE
        self.log_text = ""
        if connected:
            self._log(now, "link up")
            self.link_up_at = now
            if self.pinging:
                self._send_state(now)
        else:
            self._log(now, "link down")

    # Everything a fresh session needs, then the same again as the module re-sends it (above).
    def _send_state(self, now):
        self._ping(now)
        self._send_gains(now)
        self._send_outputs(now)
        self.settle_due = True
        kp, ki, kd, kf = GAINS
        self._log(now, "sent gains %.3f, %.3f, %.3f, %.3f, setpoint %.1f C, valve %s, pump %.0f %%, alt %s" %
                  (kp, ki, kd, kf, self.setpoint, "open" if self.valve else "closed", self.pump,
                   "on" if self.alt else "off"))

    def _ping(self, now):
        self.last_ping = now
        self.pings += 1
        self._enqueue(P_PING, [])
        self._log(now, "ping %d" % self.pings, trace=False)

    def _send_gains(self, now):
        self.last_config = now
        self._enqueue(P_HEATER, self._heater_settings())

    def _heater_settings(self):
        kp, ki, kd, kf = GAINS
        message = _f_float(1, kp) + _f_float(2, ki) + _f_float(3, kd) + _f_float(4, kf)
        delay, lag, rate = self.step
        if delay or lag or rate:  # proto3 leaves zeros out, as nanopb does
            message += _f_float(10, delay) + _f_float(11, lag) + _f_float(12, rate)
        return message

    # The display's full state (Controller.cpp): the boiler, the pump, the valve and the alt relay.
    def _send_outputs(self, now):
        self._enqueue(P_BOILER, _f_float(3, self.setpoint))
        self._enqueue(P_RELAY, _relay(RELAY_VALVE, self.valve), RELAY_VALVE)
        self._enqueue(P_PUMP, self.pump_message)
        self._enqueue(P_RELAY, _relay(RELAY_ALT, self.alt), RELAY_ALT)

    # Endpoint coalesces by kind and device index (Protocol.h coalescingKey()): the valve and the alt relay are both
    # RelayControl, and one must not replace the other.
    def _enqueue(self, kind, message, index=0):
        key = (kind, index)
        payload = _f_bytes(kind, message)
        for entry in self.queue:
            if entry[0] == key:
                entry[1] = payload
                return
        self.queue.append([key, payload])

    # Endpoint's send pump: one frame in flight until it is ACKed, resent after a timeout, given up after five resends.
    def _pump(self, now):
        if not self.connected:
            return
        if self.in_flight:
            if now - self.in_flight[2] < ACK_TIMEOUT_S:
                return
            if self.in_flight[3] >= MAX_RETRIES:
                self._log(now, "frame %d dropped: no ACK after %d resends" % (self.in_flight[0], MAX_RETRIES))
                self.in_flight = None
            else:
                self.in_flight[2] = now
                self.in_flight[3] += 1
                self._send(self.in_flight[1])
                return
        if not self.queue:
            return
        taken, self.queue = self.queue[:MAX_PAYLOADS], self.queue[MAX_PAYLOADS:]
        frame = _f_varint(1, self.next_id)
        for _, payload in taken:
            frame += _f_bytes(3, payload)
        wire = _wire([CHANNEL_PROTOCOL] + frame)
        self.in_flight = [self.next_id, wire, now, 0]
        self.next_id += 1
        self._send(wire)

    def _send(self, data):
        for b in data:
            self.uart.WriteChar(System.Byte(b))

    def command(self, kind, message, text, index=0):
        if self.connected and self.pinging:
            self._enqueue(kind, message, index)
        self._log(self._now(), text)

    def _now(self):
        return self.machine.ElapsedVirtualTime.TimeElapsed.TotalSeconds

    def _log(self, now, text, trace=True):
        Logger.Log(LogLevel.Info, "j1 module: {0} t={1:F9}", text, now)
        if trace and self.trace:
            f = open(self.trace, "a")
            f.write("[%s] j1 module: %s\n" % (TimeInterval.FromSeconds(now), text))
            f.close()


_module = None


def _the_module():
    if _module is None:
        raise Exception("start the stand-in first: module_start SETPOINT")
    return _module


def mc_module_start(setpoint=0):
    global _module
    if _module is not None:
        raise Exception("the stand-in already runs")
    _module = _Module(self.Machine, setpoint)


def mc_module_setpoint(setpoint):
    m = _the_module()
    m.setpoint = float(setpoint)
    m.command(P_BOILER, _f_float(3, m.setpoint), "setpoint %.1f C" % m.setpoint)


def mc_module_pump(power):
    m = _the_module()
    m.pump = float(power)
    m.pump_message = _f_float(3, m.pump)
    m.command(P_PUMP, m.pump_message, "pump %.0f %%" % m.pump)


def mc_module_pressure(bar):
    m = _the_module()
    m.pump = 0.0
    m.pump_message = _f_varint(2, 1) + _f_float(4, float(bar))  # mode PUMP_MODE_PRESSURE, flow limit 0 (none)
    m.command(P_PUMP, m.pump_message, "pump pressure target %.1f bar" % float(bar))


def mc_module_valve(state):
    m = _the_module()
    m.valve = int(state) != 0
    m.command(P_RELAY, _relay(RELAY_VALVE, m.valve), "valve %s" % ("open" if m.valve else "closed"), RELAY_VALVE)


def mc_module_step(delay, lag, rate):
    m = _the_module()
    m.step = (float(delay), float(lag), float(rate))
    m.command(P_HEATER, m._heater_settings(), "boiler step response %.2f s, %.2f s, %.3f C/s" % m.step)


def mc_module_alt(state):
    m = _the_module()
    m.alt = int(state) != 0
    m.command(P_RELAY, _relay(RELAY_ALT, m.alt), "alt relay %s" % ("on" if m.alt else "off"), RELAY_ALT)


def mc_module_pings(state):
    m = _the_module()
    m.pinging = int(state) != 0
    now = m._now()
    if m.pinging:
        m._log(now, "pings and commands resume")
        if m.connected:
            m.link_up_at = now
            m._send_state(now)
    else:
        m.queue = []
        m.in_flight = None  # no resend either: from here on the controller hears keepalives and ACKs only
        m._log(now, "pings and commands stop, after ping %d" % m.pings)


def mc_module_log(state):
    m = _the_module()
    m.log = int(state) != 0
    m.last_subscribe = -SUBSCRIBE_S  # at the next step, if the link is up
    m.log_text = ""
    m._log(m._now(), "controller log %s" % ("subscribed" if m.log else "ignored"))


def mc_module_status():
    m = _the_module()
    print("link %s, hearing %s, pings %d (%s), setpoint %.1f C, pump %.0f %%, valve %s, alt %s, in flight %s, log %s, "
          "last report %s" % (
              "up" if m.connected else "down", m.hearing, m.pings, "on" if m.pinging else "stopped", m.setpoint, m.pump,
              "open" if m.valve else "closed", "on" if m.alt else "off", m.in_flight[0] if m.in_flight else "none",
              "on" if m.log else "off", m.sensor))
