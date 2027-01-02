#include "DisplayLog.h"

#ifdef GM_DISPLAY_LOG

#include "ControllerLog.h"
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <algorithm>
#include <ctime>
#include <display/core/Controller.h>
#include <display/core/process/BrewProcess.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/task.h>
#include <version.h>
#ifndef GAGGIMATE_HEADLESS
#include <lvgl.h>
#endif

static constexpr char LOG_TAG[] = "DisplayLog";

namespace {

// What is not in flash yet, in the RTC memory: a restart, a crash and a watchdog leave it, a power-off does not.
#ifdef GAGGIMATE_SIM
gm::KeptText<6144> kept;
#else
RTC_NOINIT_ATTR gm::KeptText<6144> kept;
#endif

bool canWait() {
#ifdef GAGGIMATE_SIM
    return true;
#else
    return xPortCanYield();
#endif
}

} // namespace

#ifdef GAGGIMATE_SIM
// Every ESP_LOGx of the simulator (sim/platform/esp_log.h).
int gm_sim_log_printf(const char *format, ...) {
    va_list args;
    va_start(args, format);
    va_list copy;
    va_copy(copy, args);
    DisplayLog::instance().add(format, copy);
    va_end(copy);
    const int written = vfprintf(stderr, format, args);
    va_end(args);
    return written;
}
#else
// Every ESP_LOGx of the code that the Arduino core compiles ends in log_printfv(): the core links log_printf() to a wrapper of
// Espressif's (libesp_diagnostics), and that calls it. -Wl,--wrap=log_printfv brings those calls here.
extern "C" int __real_log_printfv(const char *format, va_list args);
extern "C" int __wrap_log_printfv(const char *format, va_list args) {
    DisplayLog &log = DisplayLog::instance();
    va_list copy;
    va_copy(copy, args);
    log.add(format, copy);
    va_end(copy);
    return log.isSending() ? 0 : __real_log_printfv(format, args);
}

// ESP-IDF's own libraries, which only log errors, print through this function pointer instead.
static vprintf_like_t idfPrint = nullptr;
static int keepIdfLine(const char *format, va_list args) {
    DisplayLog &log = DisplayLog::instance();
    va_list copy;
    va_copy(copy, args);
    log.add(format, copy);
    va_end(copy);
    return log.isSending() || idfPrint == nullptr ? 0 : idfPrint(format, args);
}
#endif

DisplayLog &DisplayLog::instance() {
    static DisplayLog log;
    return log;
}

void DisplayLog::begin() {
    const unsigned long started = millis();
    SemaphoreHandle_t mutex = xSemaphoreCreateMutex();
    if (mutex == nullptr || !_log.begin(PSRAM_BYTES)) {
        if (mutex != nullptr)
            vSemaphoreDelete(mutex);
        ESP_LOGE(LOG_TAG, "No memory for the display's log: it is not kept");
        return;
    }
    load(OLDER);
    load(NEWER);
    _savedTo = _log.end();
    if (!kept.valid())
        kept.clear();
    const unsigned rescued = kept.length;
    kept.read([this](const char *text, size_t length) { _log.append(text, length); });
    _lineMutex = mutex; // from here on add() keeps lines
#ifndef GAGGIMATE_SIM
    idfPrint = esp_log_set_vprintf(keepIdfLine);
#endif
    ESP_LOGI(LOG_TAG, "======== Start, version %s ========", BUILD_GIT_VERSION);
    ESP_LOGI(LOG_TAG, "Read %lu B of the log from flash and %u B from before the restart in %lu ms",
             static_cast<unsigned long>(_savedTo), rescued, millis() - started);
}

void DisplayLog::load(const char *path) {
    if (!LittleFS.exists(path))
        return;
    File file = LittleFS.open(path, "r");
    uint8_t piece[PIECE_BYTES];
    size_t length = 0;
    while (file && (length = file.read(piece, sizeof(piece))) > 0)
        _log.append(reinterpret_cast<const char *>(piece), length);
}

void DisplayLog::setup(Controller *controller, PluginManager *plugins) {
    _controller = controller;
    plugins->on("webui:server:setup", [this](Event const &event) {
        // GET /api/display/log[?since=N] (LogStore::serve()). Not part of the web UI.
        event.getPointer<AsyncWebServer>("server")->on("/api/display/log", HTTP_GET,
                                                       [this](AsyncWebServerRequest *request) { _log.serve(request); });
    });
    plugins->on("controller:brew:start", [this](Event const &) { logStart(); });
    plugins->on("controller:brew:end",
                [this](Event const &) { ESP_LOGI(LOG_TAG, "Brew ends: %.1f ml pumped", _controller->getCurrentWaterPumped()); });
    plugins->on("ota:update:start", [this](Event const &) { _updating = true; });
    plugins->on("ota:update:end", [this](Event const &) { _updating = false; });
}

void DisplayLog::add(const char *format, va_list args) {
    if (_lineMutex == nullptr || !canWait() || xSemaphoreTake(_lineMutex, pdMS_TO_TICKS(20)) != pdTRUE)
        return;
    const size_t length = gm::cleanLogLine(_line, sizeof(_line), vsnprintf(_line, sizeof(_line), format, args));
    _log.append(_line, length);
    kept.append(_line, length);
    xSemaphoreGive(_lineMutex);
}

uint64_t DisplayLog::unsaved() {
    xSemaphoreTake(_lineMutex, portMAX_DELAY);
    const uint64_t count = _log.end() - _savedTo;
    xSemaphoreGive(_lineMutex);
    return count;
}

void DisplayLog::loop() {
    if (_lineMutex == nullptr)
        return;
    if (isSending())
        sendPiece();
    const unsigned long now = millis();
    if (_passAt != 0)
        _longestPass = std::max(_longestPass, now - _passAt);
    _passAt = now;
    logMachine(now);
    if (now - _wifiAt >= WIFI_MS) {
        _wifiAt = now;
        watchState(now);
    }
#ifdef GAGGIMATE_HEADLESS
    const unsigned long sinceTouch = gm::LogSaveTimer::TOUCH_MS;
#else
    const unsigned long sinceTouch = lv_disp_get_inactive_time(nullptr);
#endif
#ifdef GM_REMOTE_LOG
    const unsigned long sinceReport = ControllerLog::instance().sinceText();
#else
    const unsigned long sinceReport = gm::LogSaveTimer::NO_REPORTS_MS;
#endif
    if (!_saving && _saveTimer.isDue(now, unsaved(), isBusy(), sinceTouch, sinceReport))
        startSave();
}

// A flash erase can lose a message from the controller (#660), so no save while the pump runs. A wait in Steam is no reason to
// put it off: the machine is often switched off right after.
bool DisplayLog::isBusy() const {
    const bool waitsInSteam = _controller->getMode() == MODE_STEAM && _controller->getCurrentPumpPower() <= 0.0f;
    return _updating || (_controller->isActive() && !waitsInSteam);
}

// In a task of its own, on core 1 like WebUIPlugin's StorageFigures: now and then LittleFS walks the whole file system to find
// free blocks, which takes over a second.
void DisplayLog::startSave() {
    _saveTimer.saved(millis());
    _saving = true;
    const BaseType_t created = xTaskCreatePinnedToCore(
        [](void *param) {
            auto *log = static_cast<DisplayLog *>(param);
            log->save();
            log->_saving = false;
            vTaskDelete(NULL);
        },
        "SaveLog", configMINIMAL_STACK_SIZE * 6, this, 1, NULL, 1);
    if (created != pdPASS)
        _saving = false; // the next minute tries again
}

void DisplayLog::save() {
    const uint64_t to = _log.end();
    const uint64_t from = std::max(_savedTo, to > MAX_SAVE_BYTES ? to - MAX_SAVE_BYTES : 0);
    const size_t written = write(from, to);
    const bool failed = from + written < to;
    if (failed && !_saveFailed)
        ESP_LOGW(LOG_TAG, "Could not save the log to flash");
    _saveFailed = failed;
    if (written == 0)
        return;
    xSemaphoreTake(_lineMutex, portMAX_DELAY);
    _savedTo = from + written;
    kept.keepNewest(_log.end() - _savedTo);
    xSemaphoreGive(_lineMutex);
}

// Returns how many bytes of the log from `from` to `to` are in flash now.
size_t DisplayLog::write(uint64_t from, uint64_t to) {
    File file = LittleFS.open(NEWER, "a");
    if (file && file.size() >= FILE_BYTES) {
        file.close();
        LittleFS.remove(OLDER);
        LittleFS.rename(NEWER, OLDER);
        file = LittleFS.open(NEWER, "a");
    }
    size_t written = 0;
    char piece[PIECE_BYTES];
    while (file && from + written < to) {
        const size_t length = static_cast<size_t>(std::min<uint64_t>(sizeof(piece), to - from - written));
        if (!_log.copy(from + written, piece, length))
            break;
        const size_t accepted = file.write(reinterpret_cast<const uint8_t *>(piece), length);
        written += accepted; // a part too: it is in the file, and the next save must not write it again
        if (accepted != length)
            break;
    }
    file.close();
    return written;
}

void DisplayLog::logMachine(unsigned long now) {
    static constexpr const char *MODES[] = {"Standby", "Brew", "Steam", "Water", "Grind"};
    if (!_controller->getClientController()->isConnected()) {
        if (const char *line = _machine.flush()) // what comes after the loss is old
            ESP_LOGI(LOG_TAG, "%s", line);
        return;
    }
    const int mode = _controller->getMode();
    const gm::MachineReading reading = {mode >= 0 && mode < 5 ? MODES[mode] : "Other mode",
                                        mode == MODE_STANDBY,
                                        _controller->isActive(),
                                        _controller->getCurrentTemp(),
                                        _controller->getTargetTemp(),
                                        _controller->getBoilerSetpoint(),
                                        _controller->getCurrentHeaterPower(),
                                        _controller->getCurrentPressure(),
                                        _controller->getCurrentPumpPower(),
                                        _controller->getCurrentPumpFlow()};
    if (const char *line = _machine.update(reading, now))
        ESP_LOGI(LOG_TAG, "%s", line);
}

// What a shot, a flush or a cooling runs with. The readings alone do not tell why the heater or the pump did what it did.
void DisplayLog::logStart() {
    const Settings &settings = _controller->getSettings();
    String profile = "?";
    {
        // Not the selected profile: a flush and a cooling have their own
        std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
        Process *process = _controller->getProcess();
        if (process != nullptr && process->getType() == MODE_BREW)
            profile = static_cast<BrewProcess *>(process)->profile.label;
    }
    ESP_LOGI(LOG_TAG, "Brew starts: profile %s, heater gains %s, pump %s, offset %d C", profile.c_str(),
             settings.getPid().c_str(), settings.getPumpModelCoeffs().c_str(), settings.getTemperatureOffset());
}

void DisplayLog::watchState(unsigned long now) {
    const bool joined = WiFi.status() == WL_CONNECTED;
    const int signal = joined ? static_cast<int>(WiFi.RSSI()) : 0;
    if (signal != 0) {
        _weakest = _weakest == 0 ? signal : std::min(_weakest, signal);
        _strongest = _strongest == 0 ? signal : std::max(_strongest, signal);
    }
    const wifi_mode_t mode = WiFi.getMode();
    const int machineMode = _controller->getMode();
    if (_stateTimer.isDue(now, machineMode, machineMode == MODE_STANDBY, joined, mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA))
        logState();
}

void DisplayLog::logState() {
    char clock[24] = "no time yet";
    const time_t now = time(nullptr);
    struct tm local{};
    if (now > 1600000000 && localtime_r(&now, &local) != nullptr)
        strftime(clock, sizeof(clock), "%Y-%m-%d %H:%M:%S", &local);
    const bool joined = WiFi.status() == WL_CONNECTED;
    const wifi_mode_t mode = WiFi.getMode();
    const bool own = mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA;
    ESP_LOGI(LOG_TAG, "%s, mode %d; home Wi-Fi %s, signal %d dBm (%d to %d); own network %s, %d on it; channel %d", clock,
             _controller->getMode(), joined ? "joined" : "not joined", joined ? static_cast<int>(WiFi.RSSI()) : 0, _weakest,
             _strongest, own ? "open" : "closed", own ? static_cast<int>(WiFi.softAPgetStationNum()) : 0,
             static_cast<int>(WiFi.channel()));
    ESP_LOGI(LOG_TAG, "Free memory: internal %u, least %u, largest piece %u; PSRAM %u; longest loop pass %lu ms; chip %.0f C",
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)), _longestPass, temperatureRead());
    _weakest = _strongest = 0;
    _longestPass = 0;
}

void DisplayLog::onSerial(char c, Print &port) {
    if (!_command.take(c) || _lineMutex == nullptr || isSending())
        return;
    _sendTo = _log.end();
    _sendFrom = _log.oldest();
    port.printf("\r\n----- display log, %lu B -----\r\n", static_cast<unsigned long>(_sendTo - _sendFrom));
    _port = &port;
}

// One piece each pass of the main loop, 10 KB/s: about what the module's serial port takes.
void DisplayLog::sendPiece() {
    Print &port = *_port;
    char piece[PIECE_BYTES];
    const size_t length = static_cast<size_t>(std::min<uint64_t>(sizeof(piece), _sendTo - _sendFrom));
    if (!_log.copy(_sendFrom, piece, length))
        return;
    const bool taken = port.write(reinterpret_cast<const uint8_t *>(piece), length) == length;
    _sendFrom += length;
    if (taken && _sendFrom < _sendTo)
        return;
    if (taken)
        port.print("\r\n----- end of the display log -----\r\n");
    _port = nullptr; // sent, or nobody reads the port
}

#endif // GM_DISPLAY_LOG
