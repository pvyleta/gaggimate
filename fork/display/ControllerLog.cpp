#include "ControllerLog.h"

#ifdef GM_REMOTE_LOG

#include "ModuleResetReport.h"
#include <ESPAsyncWebServer.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <display/core/Controller.h>
#include <esp_core_dump.h>
#include <esp_log.h>
#include <esp_rom_sys.h>
#include <esp_system.h>

namespace wire = gm_uart_log;

// The two enums are different types, and C++20 deprecates comparing them directly, so compare their values.
static constexpr bool sameReason(esp_reset_reason_t idf, gm::ModuleResetReason ours) {
    return static_cast<int>(idf) == static_cast<int>(ours);
}
static_assert(sameReason(ESP_RST_UNKNOWN, gm::MODULE_RESET_UNKNOWN) && sameReason(ESP_RST_POWERON, gm::MODULE_RESET_POWERON) &&
                  sameReason(ESP_RST_EXT, gm::MODULE_RESET_EXT) && sameReason(ESP_RST_SW, gm::MODULE_RESET_SW) &&
                  sameReason(ESP_RST_PANIC, gm::MODULE_RESET_PANIC) && sameReason(ESP_RST_INT_WDT, gm::MODULE_RESET_INT_WDT) &&
                  sameReason(ESP_RST_TASK_WDT, gm::MODULE_RESET_TASK_WDT) && sameReason(ESP_RST_WDT, gm::MODULE_RESET_WDT) &&
                  sameReason(ESP_RST_DEEPSLEEP, gm::MODULE_RESET_DEEPSLEEP) &&
                  sameReason(ESP_RST_BROWNOUT, gm::MODULE_RESET_BROWNOUT) && sameReason(ESP_RST_SDIO, gm::MODULE_RESET_SDIO),
              "esp_reset_reason_t changed: update ModuleResetReport.h");

namespace {

// Why the module last restarted, once at start. A core dump stays in flash for `gm.py coredump`.
void noteModuleReset(ControllerLog &log) {
    gm::ModuleCoreDump dump;
    size_t address = 0;
    size_t size = 0;
    if (esp_core_dump_image_get(&address, &size) == ESP_OK && size > 0) {
        dump.present = true;
        dump.bytes = static_cast<uint32_t>(size);
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH && CONFIG_ESP_COREDUMP_DATA_FORMAT_ELF
        static esp_core_dump_summary_t summary; // a few hundred bytes: kept off the caller's stack
        static char task[sizeof(summary.exc_task) + 1];
        // image_get() checks only the length; a dump cut short by a power loss would send the summary parser through
        // unchecked ELF offsets, so the checksum has to pass first. A dump that fails it is reported without a summary.
        if (esp_core_dump_image_check() == ESP_OK && esp_core_dump_get_summary(&summary) == ESP_OK) {
            memcpy(task, summary.exc_task, sizeof(summary.exc_task));
            task[sizeof(summary.exc_task)] = '\0';
            dump.summarised = true;
            dump.task = task;
            dump.pc = summary.exc_pc;
            dump.cause = summary.ex_info.exc_cause;
        }
#endif
    }
    char line[160];
    if (gm::formatModuleResetReport(line, sizeof(line), static_cast<int>(esp_reset_reason()),
                                    static_cast<unsigned>(esp_rom_get_reset_reason(0)),
                                    static_cast<unsigned>(esp_rom_get_reset_reason(1)), dump) > 0) {
        log.note("%s", line);
        ESP_LOGI("ControllerLog", "Last restart: %s", line); // for the display's own log too
    }
}

} // namespace

ControllerLog &ControllerLog::instance() {
    static ControllerLog log;
    return log;
}

void ControllerLog::setup(Controller *controller, PluginManager *plugins) {
    plugins->on("controller:link:setup", [this, controller](Event const &) { attach(*controller->getClientController()); });
    plugins->on("webui:server:setup", [this](Event const &event) { addRoutes(*event.getPointer<AsyncWebServer>("server")); });
}

void ControllerLog::attach(GaggiMateClient &client) {
    _uart = client.uartTransport();
    if (_uart == nullptr)
        return;
    _consoleMutex = xSemaphoreCreateMutex();
    if (_consoleMutex == nullptr || !_log.begin(PSRAM_BYTES, INTERNAL_BYTES)) {
        ESP_LOGE("ControllerLog", "No memory for the controller's log: it is not kept");
        if (_consoleMutex != nullptr)
            vSemaphoreDelete(_consoleMutex);
        _consoleMutex = nullptr;
        _uart = nullptr;
        _failed = true;
        return;
    }
    _uart->onChannelData(UartTransport::CHANNEL_LOG, [this](const uint8_t *data, size_t length) { onChannel(data, length); });
    client.onPumpPass([this]() { pumpStep(); });
    note("controller log over J1, %u bytes kept", static_cast<unsigned>(_log.capacity()));
    noteModuleReset(*this);
}

void ControllerLog::pumpStep() {
    const bool up = _uart->isConnected();
    if (up != _linkUp) {
        _linkUp = up;
        note("link %s", up ? "up" : "down");
        ESP_LOGI("ControllerLog", "Controller link %s", up ? "up" : "down");
        if (up) {
            _tracker.reset(); // the controller may have restarted: its frame and loss counters start again
            _subscribeDue = true;
        }
    }
    if (up && (_subscribeDue || millis() - _lastSubscribeMs >= wire::SUBSCRIBE_INTERVAL_MS))
        subscribe();
    sendConsole();
}

// A frame the transport does not take is sent again at the next pass.
void ControllerLog::subscribe() {
    const uint8_t message = wire::MSG_SUBSCRIBE;
    _subscribeDue = !_uart->sendOn(UartTransport::CHANNEL_LOG, &message, 1);
    if (!_subscribeDue)
        _lastSubscribeMs = millis();
}

void ControllerLog::sendConsole() {
    xSemaphoreTake(_consoleMutex, portMAX_DELAY);
    if (!_linkUp)
        _consoleChars = 0; // typed for a controller that is gone
    else if (_consoleChars > 0 && _uart->sendOn(UartTransport::CHANNEL_LOG, _console, 1 + _consoleChars))
        _consoleChars = 0;
    xSemaphoreGive(_consoleMutex);
}

void ControllerLog::onChannel(const uint8_t *data, size_t length) {
    wire::Text text;
    if (!wire::decodeText(data, length, text))
        return; // SUBSCRIBE and CONSOLE go the other way; anything else is from a newer controller
    _textAt = millis();
    const wire::TextTracker::Change change = _tracker.onText(text.seq, text.lost);
    if (change.framesMissed > 0)
        note("%u log frames from the controller missing", static_cast<unsigned>(change.framesMissed));
    if (change.linesLost > 0)
        note("controller dropped %lu log lines (its ring was full)", static_cast<unsigned long>(change.linesLost));
    _log.append(text.text, text.length);
    _warnings.take(text.text, text.length, millis(), [](const char *line) { ESP_LOGW("ControllerLog", "Controller: %s", line); });
}

// The module's own lines in the controller's stream, in its format but with the module's clock: [ms][I][module] text
void ControllerLog::note(const char *fmt, ...) {
    if (!_log.ready())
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
    _log.append(line, length);
}

bool ControllerLog::queueConsole(const char *chars, size_t length) {
    if (_consoleMutex == nullptr || !_linkUp || length == 0 ||
        xSemaphoreTake(_consoleMutex, pdMS_TO_TICKS(READ_WAIT_MS)) != pdTRUE)
        return false;
    length = std::min(length, wire::MAX_CONSOLE);
    const bool room = _consoleChars + length <= wire::MAX_CONSOLE;
    if (room) {
        _console[0] = wire::MSG_CONSOLE;
        memcpy(_console + 1 + _consoleChars, chars, length);
        _consoleChars += length;
    }
    xSemaphoreGive(_consoleMutex);
    return room;
}

void ControllerLog::addRoutes(AsyncWebServer &server) {
    // The controller's log and serial console, over J1. Not part of the web UI.
    server.on("/api/controller/log", HTTP_GET, [this](AsyncWebServerRequest *request) { handleLog(request); });
    server.on("/api/controller/console", HTTP_POST, [this](AsyncWebServerRequest *request) { handleConsole(request); });
}

// GET /api/controller/log[?since=N], the controller's log (LogStore::serve()). X-Log-Link says whether the wire to the
// controller is up.
void ControllerLog::handleLog(AsyncWebServerRequest *request) {
    if (_failed) {
        request->send(503, "text/plain", "no memory\n");
        return;
    }
    _log.serve(request, isLinkUp() ? "up" : "down");
}

// POST /api/controller/console with the form field `cmd`. Its characters go to the controller's serial command handler
// as if typed on the BlackPill's USB port (`S` = status dump; the answer appears in the log). 202 when taken for sending,
// 400 without `cmd`, 503 while the wire to the controller is down or earlier characters still wait.
void ControllerLog::handleConsole(AsyncWebServerRequest *request) {
    const String cmd = request->hasArg("cmd") ? request->arg("cmd") : String();
    if (cmd.length() == 0) {
        request->send(400, "text/plain", "cmd missing\n");
        return;
    }
    if (!queueConsole(cmd.c_str(), cmd.length())) {
        request->send(503, "text/plain", "controller link down or busy\n");
        return;
    }
    request->send(202, "text/plain", "sent\n");
}

#endif // GM_REMOTE_LOG
