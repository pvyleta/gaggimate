#include "ControllerLog.h"

#ifdef GM_REMOTE_LOG

#include "LogTextRing.h"
#include "ModuleResetReport.h"
#include <ESPAsyncWebServer.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <display/core/Controller.h>
#include <esp_core_dump.h>
#include <esp_heap_caps.h>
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
        }
#endif
    }
    char line[128];
    if (gm::formatModuleResetReport(line, sizeof(line), static_cast<int>(esp_reset_reason()),
                                    static_cast<unsigned>(esp_rom_get_reset_reason(0)),
                                    static_cast<unsigned>(esp_rom_get_reset_reason(1)), dump) > 0)
        log.note("%s", line);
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
    _mutex = xSemaphoreCreateMutex();
    size_t capacity = PSRAM_BYTES;
    char *storage = nullptr;
    if (_mutex != nullptr) {
        storage = static_cast<char *>(heap_caps_malloc(capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (storage == nullptr) {
            capacity = INTERNAL_BYTES;
            storage = static_cast<char *>(heap_caps_malloc(capacity, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        }
    }
    if (storage == nullptr) {
        ESP_LOGE("ControllerLog", "No memory for the controller's log: it is not kept");
        if (_mutex != nullptr)
            vSemaphoreDelete(_mutex);
        _mutex = nullptr;
        _uart = nullptr;
        _failed = true;
        return;
    }
    _ring.attach(storage, capacity);
    _uart->onChannelData(UartTransport::CHANNEL_LOG, [this](const uint8_t *data, size_t length) { onChannel(data, length); });
    client.onPumpPass([this]() { pumpStep(); });
    note("controller log over J1, %u bytes kept", static_cast<unsigned>(capacity));
    noteModuleReset(*this);
}

void ControllerLog::pumpStep() {
    const bool up = _uart->isConnected();
    if (up != _linkUp) {
        _linkUp = up;
        note("link %s", up ? "up" : "down");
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
    xSemaphoreTake(_mutex, portMAX_DELAY);
    if (!_linkUp)
        _consoleChars = 0; // typed for a controller that is gone
    else if (_consoleChars > 0 && _uart->sendOn(UartTransport::CHANNEL_LOG, _console, 1 + _consoleChars))
        _consoleChars = 0;
    xSemaphoreGive(_mutex);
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

bool ControllerLog::span(uint64_t from, bool fromGiven, uint64_t &start, uint64_t &next) {
    start = next = 0;
    if (_mutex == nullptr)
        return true; // no wired link: an empty log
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

bool ControllerLog::copy(uint64_t from, char *out, size_t length) {
    if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(READ_WAIT_MS)) != pdTRUE)
        return false;
    _ring.copy(from, out, length);
    xSemaphoreGive(_mutex);
    return true;
}

bool ControllerLog::queueConsole(const char *chars, size_t length) {
    if (_mutex == nullptr || !_linkUp || length == 0 || xSemaphoreTake(_mutex, pdMS_TO_TICKS(READ_WAIT_MS)) != pdTRUE)
        return false;
    length = std::min(length, wire::MAX_CONSOLE);
    const bool room = _consoleChars + length <= wire::MAX_CONSOLE;
    if (room) {
        _console[0] = wire::MSG_CONSOLE;
        memcpy(_console + 1 + _consoleChars, chars, length);
        _consoleChars += length;
    }
    xSemaphoreGive(_mutex);
    return room;
}

void ControllerLog::addRoutes(AsyncWebServer &server) {
    // The controller's log and serial console, over J1. Not part of the web UI.
    server.on("/api/controller/log", HTTP_GET, [this](AsyncWebServerRequest *request) { handleLog(request); });
    server.on("/api/controller/console", HTTP_POST, [this](AsyncWebServerRequest *request) { handleConsole(request); });
}

// GET /api/controller/log[?since=N], the controller's log as plain text. X-Log-Start is the offset of the first byte
// returned and X-Log-Next where to continue: a reader polls with since=<X-Log-Next>. If X-Log-Start is past its `since`, the
// bytes in between were overwritten before it asked (or the module restarted). Without `since`: the newest 16 KB, from a whole
// line on. X-Log-Link says whether the wire to the controller is up. The reply is read from the ring piece by piece as it
// is sent.
void ControllerLog::handleLog(AsyncWebServerRequest *request) {
    constexpr const char *TYPE = "text/plain; charset=utf-8";
    if (_failed) {
        request->send(503, "text/plain", "no memory\n");
        return;
    }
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
    response->addHeader("X-Log-Link", isLinkUp() ? "up" : "down");
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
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
