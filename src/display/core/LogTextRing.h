#ifndef LOG_TEXT_RING_H
#define LOG_TEXT_RING_H

#include <cstddef>
#include <cstdint>
#include <cstring>

// SQ-03: the module's copy of the controller's log (ControllerLog). Pure, so test/test_remote_log runs it on the host.
//
// Every byte ever appended has an offset, counted from 0 at the module's boot; the ring keeps the newest `capacity` bytes. A
// reader remembers the offset after the last byte it got (X-Log-Next) and asks again from there; if it fell behind, read()
// starts at the oldest byte still kept and the reader sees the jump in `start`. A position past the end (a reader from before a
// module restart) also starts over at the oldest byte.
class LogTextRing {
  public:
    // Storage is the caller's (PSRAM on the module); a ring without storage keeps nothing but still counts offsets.
    void attach(char *storage, size_t capacity) {
        _buf = storage;
        _cap = storage != nullptr ? capacity : 0;
        _end = 0;
    }

    size_t capacity() const { return _cap; }
    uint64_t begin() const { return _end > _cap ? _end - _cap : 0; }
    uint64_t end() const { return _end; }

    void append(const char *data, size_t length) {
        if (_cap == 0 || length == 0) {
            _end += length;
            return;
        }
        if (length > _cap) { // only the newest _cap bytes can stay
            _end += length - _cap;
            data += length - _cap;
            length = _cap;
        }
        const size_t pos = static_cast<size_t>(_end % _cap);
        const size_t first = length < _cap - pos ? length : _cap - pos;
        memcpy(_buf + pos, data, first);
        memcpy(_buf, data + first, length - first);
        _end += length;
    }

    // Copy at most `cap` bytes from offset `from` on; returns the count and sets `start` to the offset of the first one.
    size_t read(uint64_t from, char *out, size_t cap, uint64_t &start) const {
        if (from < begin() || from > _end)
            from = begin();
        start = from;
        const uint64_t available = _end - from;
        const size_t length = available < cap ? static_cast<size_t>(available) : cap;
        if (length == 0)
            return 0;
        const size_t pos = static_cast<size_t>(from % _cap);
        const size_t first = length < _cap - pos ? length : _cap - pos;
        memcpy(out, _buf + pos, first);
        memcpy(out + first, _buf, length - first);
        return length;
    }

    // Where to start for the newest `cap` bytes.
    uint64_t tail(size_t cap) const {
        const uint64_t kept = _end - begin();
        return _end - (kept < cap ? kept : cap);
    }

  private:
    char *_buf = nullptr;
    size_t _cap = 0;
    uint64_t _end = 0;
};

#endif // LOG_TEXT_RING_H
