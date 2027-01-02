#ifndef CONTROLLER_LOG_H
#define CONTROLLER_LOG_H

// A display plugin (Controller::setup() registers it): the module's copy of the controller's log, received over J1
// (UartTransport::CHANNEL_LOG, wire format in UartLog.h) and served at /api/controller/log on WebUIPlugin's server; serial
// commands go back through /api/controller/console. Built with -DGM_REMOTE_LOG (env:display-headless-n16r8). Design:
// remote-log.md 2.3.
#ifdef GM_REMOTE_LOG

#include "LogStore.h"
#include "MachineLog.h"
#include <Arduino.h>
#include <GaggiMateClient.h>
#include <UartLog.h>
#include <atomic>
#include <display/core/Plugin.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

class AsyncWebServer;
class AsyncWebServerRequest;

class ControllerLog : public Plugin {
  public:
    static ControllerLog &instance();

    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override {} // the link's pump task does the work

    bool isLinkUp() const { return _linkUp; }

    // Milliseconds since the controller last sent log text, or since the start. Any task.
    unsigned long sinceText() const {
        const unsigned long at = _textAt; // read before the clock: text that comes in between must not make the age negative
        return millis() - at;
    }

    // A line of the module's own in the controller's stream, in its format with the module's clock: [ms][I][module] text.
    // ControllerSlots (the controller update) logs here too, so its outcome can be read over Wi-Fi. Any task.
    void note(const char *fmt, ...) __attribute__((format(printf, 2, 3)));

  private:
    ControllerLog() = default;

    static constexpr size_t PSRAM_BYTES = 256 * 1024;
    static constexpr size_t INTERNAL_BYTES = 8 * 1024;
    static constexpr uint32_t READ_WAIT_MS = 100; // the web server's task waits no longer for the console

    UartTransport *_uart = nullptr;
    LogStore _log;
    SemaphoreHandle_t _consoleMutex = nullptr; // guards _console
    gm_uart_log::TextTracker _tracker;         // pump task only
    gm::WarningPicker _warnings;               // pump task only: for the display's own log
    std::atomic<bool> _linkUp{false};
    std::atomic<unsigned long> _textAt{0};
    bool _failed = false;       // no memory for the log: the routes say so
    bool _subscribeDue = false; // pump task only: not sent yet
    unsigned long _lastSubscribeMs = 0;
    uint8_t _console[1 + gm_uart_log::MAX_CONSOLE]{}; // a CONSOLE frame waiting for the pump task
    size_t _consoleChars = 0;

    // Hook onto the wired link, before the client's pump task starts. Without a wired link the log stays empty.
    void attach(GaggiMateClient &client);
    void addRoutes(AsyncWebServer &server);
    void handleLog(AsyncWebServerRequest *request);
    void handleConsole(AsyncWebServerRequest *request);

    // Queue characters for the controller's serial command handler; false if the link is down or the queue is full.
    bool queueConsole(const char *chars, size_t length);

    void onChannel(const uint8_t *data, size_t length); // pump task
    void pumpStep();                                    // pump task
    void sendConsole();                                 // pump task
    void subscribe();                                   // pump task
};

#endif // GM_REMOTE_LOG
#endif // CONTROLLER_LOG_H
