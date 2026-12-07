#pragma once
// STM32 port, SQ-03: the pure part of the controller's remote log (src/controller/stm32_remote_log.cpp), free of FreeRTOS and
// Arduino so that test/test_remote_log runs it on the host. Every finished log line goes into this ring as well as to USB; the
// server's pump task takes whole lines out and sends them to the module over J1 (lib/NanoPbComm/src/uart/UartLog.h).
#include <stddef.h>
#include <stdint.h>

namespace gm_remote_log {

// A ring of whole lines, oldest first. push() never refuses a line that fits the ring: it drops the oldest whole lines to make
// room and counts them in lost(). A line longer than the ring is dropped and counted. take() removes as many whole lines from
// the front as fit; a front line longer than the caller's buffer comes out in pieces, so the ring always drains. A "line" ends
// with '\n'; text pushed without one joins the next push.
template <size_t N> class LineRing {
    static_assert(N > 0, "empty ring");

  public:
    size_t size() const { return _size; }
    bool empty() const { return _size == 0; }
    uint32_t lost() const { return _lost; }

    void push(const char *line, size_t length) {
        if (length == 0)
            return;
        if (length > N) {
            ++_lost;
            return;
        }
        while (N - _size < length && _size > 0) // with length <= N an empty ring always has room; the check only bounds the loop
            dropFront();
        size_t tail = (_head + _size) % N;
        for (size_t i = 0; i < length; ++i) {
            _buf[tail] = line[i];
            tail = tail + 1 == N ? 0 : tail + 1;
        }
        _size += length;
    }

    // Copy whole lines from the front into `out` (at most `cap` bytes) and remove them; returns the bytes copied.
    size_t take(char *out, size_t cap) {
        size_t taken = 0;
        while (_size > 0) {
            size_t line = frontLineLength();
            if (line > cap - taken) {
                if (taken > 0)
                    break;      // the next line goes in the next frame
                line = cap;     // one line longer than a whole frame: send it in pieces
            }
            if (line == 0)
                break;
            for (size_t i = 0; i < line; ++i) {
                out[taken + i] = _buf[_head];
                _head = _head + 1 == N ? 0 : _head + 1;
            }
            _size -= line;
            taken += line;
        }
        return taken;
    }

  private:
    char _buf[N];
    size_t _head = 0;
    size_t _size = 0;
    uint32_t _lost = 0;

    // Bytes up to and including the first '\n', or everything if there is none.
    size_t frontLineLength() const {
        size_t index = _head;
        for (size_t i = 0; i < _size; ++i) {
            if (_buf[index] == '\n')
                return i + 1;
            index = index + 1 == N ? 0 : index + 1;
        }
        return _size;
    }

    void dropFront() {
        const size_t line = frontLineLength();
        _head = (_head + line) % N;
        _size -= line;
        ++_lost;
    }
};

} // namespace gm_remote_log
