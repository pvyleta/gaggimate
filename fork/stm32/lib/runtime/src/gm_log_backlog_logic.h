#pragma once
// STM32 port: the pure part of the log backlog (gm_usb_log.cpp), free of FreeRTOS and Arduino so that test/fork/test_log_backlog can
// run it on the host. A task that logs a burst of lines (the serial `S` status dump, about 26 lines and 1.4 KB) would lose all
// but the first 255 bytes, because gm_log never waits for the USB host (gm_usb_log_logic.h). Instead it parks the lines here and
// sends them a line at a time on its later passes, each only when the transmit queue has room for all of it.
#include <stddef.h>
#include <string.h>

namespace gm_usb_log {

// Whole lines, oldest first. append() refuses a line that does not fit (the caller counts it as dropped) and never overwrites;
// front() gives the oldest line through its '\n', pop() removes it. Room freed at the front is reused by moving the rest down
// when a new line would not fit at the end.
template <size_t N> class Backlog {
  public:
    bool empty() const { return _head == _tail; }
    size_t size() const { return _tail - _head; }

    bool append(const char *line, size_t length) {
        if (length == 0 || length > N)
            return false;
        if (length > N - _tail && _head > 0) {
            memmove(_buf, _buf + _head, _tail - _head);
            _tail -= _head;
            _head = 0;
        }
        if (length > N - _tail)
            return false;
        memcpy(_buf + _tail, line, length);
        _tail += length;
        return true;
    }

    // The oldest line through its '\n' (or all that is left): sets `line`, returns its length; 0 if empty.
    size_t front(const char *&line) const {
        if (empty())
            return 0;
        line = _buf + _head;
        const void *end = memchr(line, '\n', _tail - _head);
        return end != nullptr ? static_cast<size_t>(static_cast<const char *>(end) - line) + 1 : _tail - _head;
    }

    void pop(size_t length) {
        _head = length < _tail - _head ? _head + length : _tail;
        if (_head == _tail)
            clear();
    }

    void clear() {
        _head = 0;
        _tail = 0;
    }

  private:
    char _buf[N] = {};
    size_t _head = 0;
    size_t _tail = 0;
};

} // namespace gm_usb_log
