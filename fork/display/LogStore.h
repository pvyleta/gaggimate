#ifndef LOG_STORE_H
#define LOG_STORE_H

// A log kept in RAM that the web server's task reads while other tasks add to it: a LogTextRing with its memory and its lock,
// and the answer to GET <log>?since=N. ControllerLog and DisplayLog each hold one.

#include "LogTextRing.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

class AsyncWebServerRequest;

class LogStore {
  public:
    // `psramBytes` of PSRAM, or `internalBytes` of internal RAM if no PSRAM is free. False if there is neither; the log then
    // stays empty.
    bool begin(size_t psramBytes, size_t internalBytes = 0);
    bool ready() const { return _mutex != nullptr; }
    size_t capacity() const { return _ring.capacity(); }

    void append(const char *text, size_t length);
    uint64_t end();
    uint64_t oldest();
    // LogTextRing::copy(); false if the ring is busy
    bool copy(uint64_t from, char *out, size_t length);

    // Answers `since` as remote-log.md 3.1 describes. `link` goes out as X-Log-Link unless it is null.
    void serve(AsyncWebServerRequest *request, const char *link = nullptr);

  private:
    static constexpr size_t MAX_REPLY_BYTES = 16 * 1024;
    static constexpr uint32_t READ_WAIT_MS = 100; // the web server's task waits no longer for the ring

    LogTextRing _ring;
    SemaphoreHandle_t _mutex = nullptr;

    // The offsets of a reply: from `from`, or the newest bytes from a whole line on if `fromGiven` is false. False if the
    // ring is busy.
    bool span(uint64_t from, bool fromGiven, uint64_t &start, uint64_t &next);
};

#endif // LOG_STORE_H
