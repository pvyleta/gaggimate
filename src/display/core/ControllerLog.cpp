#include "ControllerLog.h"

#ifdef GM_REMOTE_LOG

#include <cstdarg>
#include <cstdio>
#include <esp_heap_caps.h>

namespace wire = gm_uart_log;

ControllerLog &ControllerLog::instance() {
    static ControllerLog log;
    return log;
}

void ControllerLog::attach(GaggiMateClient &client) {
    _uart = client.uartTransport();
    if (_uart == nullptr)
        return;
    _mutex = xSemaphoreCreateMutex();
    if (_mutex == nullptr) {
        _uart = nullptr;
        return;
    }
    size_t capacity = PSRAM_BYTES;
    auto *storage = static_cast<char *>(heap_caps_malloc(capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (storage == nullptr) {
        capacity = INTERNAL_BYTES;
        storage = static_cast<char *>(heap_caps_malloc(capacity, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    }
    _ring.attach(storage, capacity);
    _uart->onChannelData(UartTransport::CHANNEL_LOG, [this](const uint8_t *data, size_t length) { onChannel(data, length); });
    client.onPumpPass([this]() { pumpStep(); });
    note("controller log over J1, %u bytes kept", static_cast<unsigned>(capacity));
}

void ControllerLog::pumpStep() {
    const bool up = _uart->isConnected();
    if (up != _linkUp) {
        _linkUp = up;
        note("link %s", up ? "up" : "down");
        if (up) {
            _tracker.reset(); // the controller may have restarted: its frame and loss counters start again
            subscribe();
        }
        return;
    }
    if (up && millis() - _lastSubscribeMs >= wire::SUBSCRIBE_INTERVAL_MS)
        subscribe();
}

void ControllerLog::subscribe() {
    const uint8_t message = wire::MSG_SUBSCRIBE;
    _uart->sendOn(UartTransport::CHANNEL_LOG, &message, 1);
    _lastSubscribeMs = millis();
}

void ControllerLog::onChannel(const uint8_t *data, size_t length) {
    wire::Text text;
    if (!wire::decodeText(data, length, text))
        return; // SUBSCRIBE and CONSOLE go the other way; anything else is from a newer controller
    const wire::TextTracker::Change change = _tracker.onText(text.seq, text.lost);
    if (change.framesMissed > 0)
        note("%u log frames from the controller missing", static_cast<unsigned>(change.framesMissed));
    if (change.linesLost > 0)
        note("controller dropped %lu log lines (its ring was full)", static_cast<unsigned long>(change.linesLost));
    append(text.text, text.length);
}

void ControllerLog::append(const char *text, size_t length) {
    xSemaphoreTake(_mutex, portMAX_DELAY);
    _ring.append(text, length);
    xSemaphoreGive(_mutex);
}

// The module's own lines in the controller's stream, in its format but with the module's clock: [ms][I][module] text
void ControllerLog::note(const char *fmt, ...) {
    if (_mutex == nullptr)
        return; // not attached: no wired link, so no log to add to
    char line[160];
    int used = snprintf(line, sizeof(line) - 2, "[%lu][I][module] ", millis());
    if (used < 0 || used >= static_cast<int>(sizeof(line) - 2))
        return;
    va_list args;
    va_start(args, fmt);
    const int more = vsnprintf(line + used, sizeof(line) - 2 - used, fmt, args);
    va_end(args);
    if (more < 0)
        return;
    size_t length = static_cast<size_t>(used) + static_cast<size_t>(more);
    if (length > sizeof(line) - 3)
        length = sizeof(line) - 3; // cut, as vsnprintf did
    line[length++] = '\r';
    line[length++] = '\n';
    append(line, length);
}

size_t ControllerLog::read(uint64_t from, bool fromGiven, char *out, size_t cap, uint64_t &start, uint64_t &next) {
    start = next = 0;
    if (_mutex == nullptr)
        return 0;
    xSemaphoreTake(_mutex, portMAX_DELAY);
    if (!fromGiven)
        from = _ring.tail(cap);
    size_t length = _ring.read(from, out, cap, start);
    // A look without a position should begin at a whole line: true at offset 0 or right after a '\n' that is still kept.
    bool atLineStart = true;
    if (!fromGiven && start > 0) {
        char before = 0;
        uint64_t at = 0;
        atLineStart = start > _ring.begin() && _ring.read(start - 1, &before, 1, at) == 1 && at == start - 1 && before == '\n';
    }
    xSemaphoreGive(_mutex);
    next = start + length;
    if (!atLineStart) {
        // Started mid-line: begin at the next whole line.
        const void *newline = memchr(out, '\n', length);
        if (newline != nullptr) {
            const size_t skip = static_cast<const char *>(newline) - out + 1;
            memmove(out, out + skip, length - skip);
            length -= skip;
            start += skip;
        }
    }
    return length;
}

bool ControllerLog::sendConsole(const char *chars, size_t length) {
    if (_uart == nullptr || !_linkUp || length == 0)
        return false;
    uint8_t message[1 + wire::MAX_CONSOLE];
    message[0] = wire::MSG_CONSOLE;
    if (length > wire::MAX_CONSOLE)
        length = wire::MAX_CONSOLE;
    memcpy(message + 1, chars, length);
    return _uart->sendOn(UartTransport::CHANNEL_LOG, message, 1 + length);
}

#endif // GM_REMOTE_LOG
