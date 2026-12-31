#ifndef DISPLAY_LOG_H
#define DISPLAY_LOG_H

// The display's own log, kept in RAM and saved to flash, so that a fault can be read after it happened: over Wi-Fi at
// /api/display/log, over USB with the command SHOWLOG, and after a restart, a crash or a power-off. Built with -DGM_DISPLAY_LOG
// and -Wl,--wrap=log_printfv. Design: fork/docs/architecture/display-log.md.
#ifdef GM_DISPLAY_LOG

#include "DisplayLogText.h"
#include "LogStore.h"
#include "MachineLog.h"
#include <Arduino.h>
#include <atomic>
#include <cstdarg>
#include <display/core/Plugin.h>

class DisplayLog : public Plugin {
  public:
    static DisplayLog &instance();

    // Right after LittleFS is mounted: reads the saved log back, and from here on keeps every line.
    void begin();

    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

    // A log line, from any task. Interrupts and critical sections are left out: they cannot wait for the lock.
    void add(const char *format, va_list args);

    // While the log goes out over USB, new lines are only kept, so that they do not land in the middle of it.
    bool isSending() const { return _port != nullptr; }
    // Each character that arrives on the USB port. After the command's last one the log goes out on `port`.
    void onSerial(char c, Print &port);

  private:
    DisplayLog() = default;

    static constexpr size_t PSRAM_BYTES = 512 * 1024;
    static constexpr size_t FILE_BYTES = 128 * 1024;    // the newer file becomes the older one at this size
    static constexpr size_t MAX_SAVE_BYTES = 32 * 1024; // of one save; a flood of lines is not worth more of the flash
    static constexpr size_t PIECE_BYTES = 512;
    static constexpr unsigned long WIFI_MS = 5000; // how often the Wi-Fi is looked at
    static constexpr const char *NEWER = "/log.txt";
    static constexpr const char *OLDER = "/log-old.txt";

    Controller *_controller = nullptr;
    LogStore _log;
    SemaphoreHandle_t _lineMutex = nullptr; // guards _line, _savedTo and the text kept for a restart
    char _line[320];
    uint64_t _savedTo = 0;

    gm::LogSaveTimer _saveTimer;
    std::atomic<bool> _saving{false};
    bool _saveFailed = false;
    bool _updating = false;

    gm::MachineLog _machine;
    gm::StateTimer _stateTimer;
    unsigned long _wifiAt = 0;
    int _weakest = 0; // the home Wi-Fi's signal since the last state line, dBm; 0: none yet
    int _strongest = 0;
    unsigned long _passAt = 0;
    unsigned long _longestPass = 0; // of the main loop since the last state line, ms

    gm::WordWatch _command{"SHOWLOG\n"};
    std::atomic<Print *> _port{nullptr};
    uint64_t _sendFrom = 0;
    uint64_t _sendTo = 0;

    void load(const char *path);
    uint64_t unsaved();
    void startSave();
    void save();
    size_t write(uint64_t from, uint64_t to);
    void logMachine(unsigned long now);
    void watchState(unsigned long now);
    void logState();
    void logStart();
    bool isBusy() const;
    void sendPiece();
};

#endif // GM_DISPLAY_LOG
#endif // DISPLAY_LOG_H
