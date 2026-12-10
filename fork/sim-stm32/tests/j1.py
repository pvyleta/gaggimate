# J1 from the test's side, as Renode monitor commands (IronPython 2.7, loaded with `include @j1.py`).
# A stand-in for the module's update sender, small enough to read in one go, so the tests can drive the bootloader's real
# update mode without the module's own code (SQ-07 stage 5 would run that, and is not built). The framing is
# UartFraming.h (COBS of channel, data and CRC-16/CCITT-FALSE little-endian, then a 0x00) and the requests are
# UartOta.h's; dma.robot checks this file against the bytes that test/fork/test_frozen_link records, so it cannot drift from
# what the board expects.
#
# Bytes go into USART2 as received bytes (the UART's WriteChar), all at once at the current virtual time; the tests pace
# long transfers themselves. Each command that sends a request prints, as hex, the answer frame the board sends for
# success, for Wait For Bytes On Uart.
#
#   j1_send "05 01 05 9B 7E 00"     raw bytes
#   j1_fill 1000 0                  1000 copies of one byte
#   j1_request "05"                 one frame on the OTA channel with this payload
#   j1_answer 2 0 1024              the frame the board answers DATA (2) with: status 0, value 1024
#   j1_begin $slot                  BEGIN with the size and MD5 of slot.bin's image (the bytes after the 512 B header)
#   j1_data $slot 3                 DATA with the image's chunk 3 (1024 B each)
#   j1_chunks $slot                 how many chunks the image has
#   j1_size $slot                   the image's size in bytes
#   j1_end                          END
#   j1_info 1                       INFO; prints the start of the bootloader's answer when its free slot is 1 (T-37)
#   j1_activate $slot 0             ACTIVATE slot 0 with the MD5 of slot.bin's image (T-76)

import clr
import System

clr.AddReference("System.Security.Cryptography")
from System.Security.Cryptography import MD5

CHANNEL_OTA = 1
CHUNK_SIZE = 1024
HEADER_BYTES = 512
RESPONSE_FLAG = 0x80
CMD_BEGIN, CMD_DATA, CMD_END = 1, 2, 3
CMD_INFO, CMD_ACTIVATE = 5, 6  # UartOtaSlots.h
INFO_LAYOUT = 1
WHO_BOOTLOADER, SLOT_NONE = 1, 0xFF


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
            if code == 0xFF:  # a full group closes without an implied zero
                out[code_at] = code
                code_at = len(out)
                out.append(0)
                code = 1
    out[code_at] = code
    return out


def _frame(payload, channel=CHANNEL_OTA):
    body = [channel] + list(payload)
    crc = _crc16(body)
    return _cobs(body + [crc & 0xFF, crc >> 8]) + [0]


def _u32(value):
    return [value & 0xFF, (value >> 8) & 0xFF, (value >> 16) & 0xFF, (value >> 24) & 0xFF]


def _hex(data):
    return " ".join("%02X" % b for b in data)


def _bytes(text):
    return [int(x, 16) for x in str(text).replace(",", " ").split()] if " " in str(text) else \
        [int(str(text)[i:i + 2], 16) for i in range(0, len(str(text)), 2)]


def _uart():
    return self.Machine["sysbus.usart2"]


def _send(data):
    uart = _uart()
    for b in data:
        uart.WriteChar(System.Byte(b))


def _image(path):
    return [int(b) for b in System.IO.File.ReadAllBytes(str(path))][HEADER_BYTES:]


def _answer(cmd, status, value):
    return _frame([cmd | RESPONSE_FLAG, status] + _u32(value))


def mc_j1_send(text):
    _send(_bytes(text))


def mc_j1_fill(count, value=0):
    _send([int(value)] * int(count))


def mc_j1_request(text):
    _send(_frame(_bytes(text)))


def mc_j1_frame_hex(text, channel=CHANNEL_OTA):
    print(_hex(_frame(_bytes(text), int(channel))))


def mc_j1_answer(cmd, status, value):
    print(_hex(_answer(int(cmd), int(status), int(value))))


def mc_j1_begin(path, size=None):
    image = _image(path)
    digest = MD5.Create().ComputeHash(System.Array[System.Byte](image))
    size = len(image) if size is None else int(size)
    _send(_frame([CMD_BEGIN] + _u32(size) + [int(b) for b in digest]))
    print(_hex(_answer(CMD_BEGIN, 0, 0)))


def mc_j1_size(path):
    print(len(_image(path)))


def mc_j1_chunks(path):
    print((len(_image(path)) + CHUNK_SIZE - 1) // CHUNK_SIZE)


def mc_j1_data(path, index):
    image = _image(path)
    offset = int(index) * CHUNK_SIZE
    chunk = image[offset:offset + CHUNK_SIZE]
    _send(_frame([CMD_DATA] + _u32(offset) + chunk))
    print(_hex(_answer(CMD_DATA, 0, offset + len(chunk))))


def mc_j1_end(path):
    _send(_frame([CMD_END]))
    print(_hex(_answer(CMD_END, 0, len(_image(path)))))


# The INFO answer is 198 B and carries the slot headers, so the tests match only its start: the 6 B response, then who
# answers (the bootloader), the running slot (none) and the free slot. Those bytes framed, up to the free slot: the frame's
# last code byte stands for what follows and is dropped. The application's answer starts differently (who = 0).
def mc_j1_info(free):
    _send(_frame([CMD_INFO]))
    head = [CMD_INFO | RESPONSE_FLAG, 0] + _u32(INFO_LAYOUT) + [WHO_BOOTLOADER, SLOT_NONE, int(free), 0]
    print(_hex(_cobs([CHANNEL_OTA] + head)[:-1]))


# The start of the INFO answer on to slot A: after the head, the bootloader's version, then slot A's flags (bit 0 valid,
# 1 confirmed, 2 rejected), reject reason, boot words used and failures. The last of these must be 0: only then is the
# frame's last code byte one that [:-1] may drop.
def mc_j1_info_slot_a(free, version, flags, reason, boots, failures):
    _send(_frame([CMD_INFO]))
    head = [CMD_INFO | RESPONSE_FLAG, 0] + _u32(INFO_LAYOUT) + [WHO_BOOTLOADER, SLOT_NONE, int(free), 0]
    print(_hex(_cobs([CHANNEL_OTA] + head + _u32(int(version))
                     + [int(flags), int(reason), int(boots), int(failures)])[:-1]))


# ACTIVATE (UartOtaSlots.h encodeActivate()): the slot, then the MD5 the slot's header must hold, here that of slot.bin's image.
# Prints nothing: the tests name the answer they expect with j1_answer.
def mc_j1_activate(path, slot):
    digest = MD5.Create().ComputeHash(System.Array[System.Byte](_image(path)))
    _send(_frame([CMD_ACTIVATE, int(slot)] + [int(b) for b in digest]))
