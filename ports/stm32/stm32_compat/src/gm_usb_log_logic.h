#pragma once
// STM32 port, T-17: the pure part of "a log write never waits for the USB host", testable on the PC (test/test_usb_log_logic).
// No Arduino, FreeRTOS or USB headers here. The firmware side is gm_usb_log.h.
//
// Why the rule exists: USBSerial::write() copies what fits into a transmit queue of a few 64-byte packets and then loops, without
// yielding, while bytes are left over and the port still looks connected (STM32duino core, USBSerial.cpp). A write larger than
// the free room therefore holds its task until the host has read enough, and a host that has the port open but does not read
// holds it for good. So nothing may be written unless all of it fits, which is decided here, and checked and written under one
// critical section so no other task can use the room in between (gm_usb_log.h).
#include <stddef.h>

namespace gm_usb_log {

enum class Verdict {
    NoHost, // no terminal has the port open: nothing to send, and not a loss
    NoRoom, // the queue cannot take all of it now: drop the line, and count it
    Fits,   // may be written, or (as the result of gm_usb_try_write) was written
};

// hostOpen is Serial.dtr(), freeBytes is Serial.availableForWrite() (an int, never trusted to be non-negative) and length is the
// whole write, line ending included. All of the write must fit: a partial write is the spin loop.
constexpr Verdict judge(bool hostOpen, int freeBytes, size_t length) {
    if (!hostOpen)
        return Verdict::NoHost;
    if (freeBytes < 0 || static_cast<size_t>(freeBytes) < length)
        return Verdict::NoRoom;
    return Verdict::Fits;
}

// `buffer` (bufferSize bytes) holds text that snprintf/vsnprintf formatted into its first bufferSize - 2 bytes; `printed` is the
// length they returned, which is the length the text would have had without truncation. Cuts the text to what was really stored,
// appends CR LF and returns the number of bytes to write (the text and the CR LF), or 0 if there is nothing to write. The
// result never exceeds bufferSize. The caller's text capacity is therefore bufferSize - 2, of which bufferSize - 3 are
// characters.
inline size_t finishLine(char *buffer, size_t bufferSize, int printed) {
    if (buffer == nullptr || bufferSize < 3 || printed < 0)
        return 0;
    size_t length = static_cast<size_t>(printed);
    if (length > bufferSize - 3)
        length = bufferSize - 3; // snprintf stored this much, then its NUL
    buffer[length++] = '\r';
    buffer[length++] = '\n';
    return length;
}

} // namespace gm_usb_log
