#include "LogStore.h"

#if defined(GM_REMOTE_LOG) || defined(GM_DISPLAY_LOG)

#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <algorithm>
#include <cstdio>
#include <esp_heap_caps.h>

bool LogStore::begin(size_t psramBytes, size_t internalBytes) {
    size_t capacity = psramBytes;
    char *storage = static_cast<char *>(heap_caps_malloc(capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (storage == nullptr && internalBytes > 0) {
        capacity = internalBytes;
        storage = static_cast<char *>(heap_caps_malloc(capacity, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    }
    if (storage == nullptr)
        return false;
    SemaphoreHandle_t mutex = xSemaphoreCreateMutex();
    if (mutex == nullptr) {
        heap_caps_free(storage);
        return false;
    }
    _ring.attach(storage, capacity);
    _mutex = mutex;
    return true;
}

void LogStore::append(const char *text, size_t length) {
    if (_mutex == nullptr)
        return;
    xSemaphoreTake(_mutex, portMAX_DELAY);
    _ring.append(text, length);
    xSemaphoreGive(_mutex);
}

uint64_t LogStore::end() {
    if (_mutex == nullptr)
        return 0;
    xSemaphoreTake(_mutex, portMAX_DELAY);
    const uint64_t end = _ring.end();
    xSemaphoreGive(_mutex);
    return end;
}

uint64_t LogStore::oldest() {
    if (_mutex == nullptr)
        return 0;
    xSemaphoreTake(_mutex, portMAX_DELAY);
    const uint64_t begin = _ring.begin();
    xSemaphoreGive(_mutex);
    return begin;
}

bool LogStore::span(uint64_t from, bool fromGiven, uint64_t &start, uint64_t &next) {
    start = next = 0;
    if (_mutex == nullptr)
        return true;
    if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(READ_WAIT_MS)) != pdTRUE)
        return false;
    if (!fromGiven)
        start = _ring.lineStart(_ring.tail(MAX_REPLY_BYTES));
    else
        start = from < _ring.begin() || from > _ring.end() ? _ring.begin() : from; // as LogTextRing::read()
    next = start + std::min<uint64_t>(_ring.end() - start, MAX_REPLY_BYTES);
    xSemaphoreGive(_mutex);
    return true;
}

bool LogStore::copy(uint64_t from, char *out, size_t length) {
    if (_mutex == nullptr || xSemaphoreTake(_mutex, pdMS_TO_TICKS(READ_WAIT_MS)) != pdTRUE)
        return false;
    _ring.copy(from, out, length);
    xSemaphoreGive(_mutex);
    return true;
}

// The log as plain text. X-Log-Start is the offset of the first byte returned and X-Log-Next where to continue: a reader polls
// with since=<X-Log-Next>. If X-Log-Start is past its `since`, the bytes in between were overwritten before it asked (or the
// module restarted). Without `since`: the newest 16 KB, from a whole line on. The reply is read from the ring piece by piece as
// it is sent.
void LogStore::serve(AsyncWebServerRequest *request, const char *link) {
    constexpr const char *TYPE = "text/plain; charset=utf-8";
    const bool fromGiven = request->hasArg("since");
    uint64_t from = 0;
    if (fromGiven && !parseLogOffset(request->arg("since").c_str(), from)) {
        request->send(400, "text/plain", "since is not an offset\n");
        return;
    }
    uint64_t start = 0;
    uint64_t next = 0;
    if (!span(from, fromGiven, start, next)) {
        request->send(503, "text/plain", "log busy\n");
        return;
    }
    const size_t length = static_cast<size_t>(next - start);
    AsyncWebServerResponse *response =
        length == 0 ? request->beginResponse(200, TYPE, reinterpret_cast<const uint8_t *>(""), 0)
                    : request->beginResponse(TYPE, length, [this, start, length](uint8_t *out, size_t room, size_t index) {
                          const size_t piece = std::min(room, length - index);
                          return copy(start + index, reinterpret_cast<char *>(out), piece)
                                     ? piece
                                     : static_cast<size_t>(RESPONSE_TRY_AGAIN);
                      });
    if (response == nullptr) {
        request->send(503, "text/plain", "no memory\n");
        return;
    }
    char number[24];
    snprintf(number, sizeof(number), "%llu", static_cast<unsigned long long>(start));
    response->addHeader("X-Log-Start", number);
    snprintf(number, sizeof(number), "%llu", static_cast<unsigned long long>(next));
    response->addHeader("X-Log-Next", number);
    if (link != nullptr)
        response->addHeader("X-Log-Link", link);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

#endif // GM_REMOTE_LOG || GM_DISPLAY_LOG
