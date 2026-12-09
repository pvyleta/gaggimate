#ifndef CONTROLLER_LOG_H
#define CONTROLLER_LOG_H

// SQ-03: the module's copy of the controller's log, received over J1 (UartTransport::CHANNEL_LOG, wire format in UartLog.h)
// and served by WebUIPlugin at /api/controller/log; serial commands go back through /api/controller/console. Built with
// -DGM_REMOTE_LOG (env:display-headless-n16r8). Design: docs/fork/side-quests/SQ-03-controller-log-over-wifi.md section 3.3.
#ifdef GM_REMOTE_LOG

#include "LogTextRing.h"
#include <Arduino.h>
#include <GaggiMateClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <uart/UartLog.h>

class ControllerLog {
  public:
    static ControllerLog &instance();

    // Hook onto the wired link; call after GaggiMateClient::enableUart() and before init(). Without a wired link it stays empty.
    void attach(GaggiMateClient &client);

    // Copy at most `cap` bytes from offset `from` (or the newest `cap` bytes if `fromGiven` is false, starting at a line);
    // sets `start` to the offset of the first byte returned and `next` to where a reader continues. Any task.
    size_t read(uint64_t from, bool fromGiven, char *out, size_t cap, uint64_t &start, uint64_t &next);

    // Send characters to the controller's serial command handler; false if the link is down or nothing was sent. Any task.
    bool sendConsole(const char *chars, size_t length);

    bool isLinkUp() const { return _linkUp; }

    // A line of the module's own in the controller's stream, in its format with the module's clock: [ms][I][module] text.
    // SQ-02's controller update (ControllerSlots) logs here too, so its outcome can be read over Wi-Fi. Any task.
    void note(const char *fmt, ...) __attribute__((format(printf, 2, 3)));

  private:
    ControllerLog() = default;

    static constexpr size_t PSRAM_BYTES = 32 * 1024;
    static constexpr size_t INTERNAL_BYTES = 8 * 1024;

    UartTransport *_uart = nullptr;
    SemaphoreHandle_t _mutex = nullptr; // guards _ring
    LogTextRing _ring;
    gm_uart_log::TextTracker _tracker; // pump task only
    volatile bool _linkUp = false;
    unsigned long _lastSubscribeMs = 0;

    void onChannel(const uint8_t *data, size_t length); // pump task
    void pumpStep();                                    // pump task
    void subscribe();
    void append(const char *text, size_t length);
};

#endif // GM_REMOTE_LOG
#endif // CONTROLLER_LOG_H
