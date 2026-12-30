#pragma once
// STM32 port: stand-in for Arduino-ESP32's Preferences (NVS). RAM only: nothing survives a reset.
//
// The controller stores one blob ("machine-hw"/"config") and only for dual boiler machines, so a Gaggiuino v3 build never
// writes it. A dual boiler build would lose its configuration at every reset: putBytes() still reports success, because
// GaggiMateController::storeMachineHardware() takes a failure as a hardware configuration error and never accepts the
// configuration. It logs a warning instead. A persistent version would have to write flash only while the heater, pump and valve
// are off: a sector erase takes 0.25 to 2 s (firmware-update.md 2), and code that runs from flash is expected to stall meanwhile.
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "esp_compat.h"

class Preferences {
  public:
    bool begin(const char *name, bool readOnly = false) {
        (void)name;
        _readOnly = readOnly;
        return true;
    }
    void end() {}

    size_t getBytesLength(const char *key) const { return matches(key) ? _length : 0; }
    size_t getBytes(const char *key, void *buffer, size_t length) const {
        if (!matches(key) || length < _length)
            return 0;
        std::memcpy(buffer, _blob, _length);
        return _length;
    }
    size_t putBytes(const char *key, const void *value, size_t length) {
        // A key that does not fit is refused, as NVS refuses it; cut short, it would never be found again.
        if (_readOnly || length > sizeof(_blob) || std::strlen(key) >= sizeof(_key))
            return 0;
        std::strncpy(_key, key, sizeof(_key) - 1);
        std::memcpy(_blob, value, length);
        _length = length;
        ESP_LOGW("Preferences", "\"%s\" is kept in RAM only: it is gone at the next reset", key);
        return length;
    }

  private:
    bool matches(const char *key) const { return _length != 0 && std::strncmp(_key, key, sizeof(_key)) == 0; }

    bool _readOnly = false;
    // Shared by every instance, like NVS shared by every namespace handle.
    static inline char _key[16] = {};
    static inline uint8_t _blob[256] = {};
    static inline size_t _length = 0;
};
