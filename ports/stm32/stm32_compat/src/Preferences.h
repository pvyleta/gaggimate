#pragma once
// STM32 spike: Arduino-ESP32's Preferences (NVS) stand-in. RAM only: nothing survives a reset.
//
// The controller stores one blob ("machine-hw"/"config") and only for dual boiler machines, so a Gaggiuino v3 build never
// writes it. A persistent version belongs in the flash-emulated EEPROM; note that an F411 flash sector erase stalls the
// whole CPU for a long time, so it may only be written while the heater, pump and valve are off.
#include <cstddef>
#include <cstdint>
#include <cstring>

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
        if (_readOnly || length > sizeof(_blob))
            return 0;
        std::strncpy(_key, key, sizeof(_key) - 1);
        std::memcpy(_blob, value, length);
        _length = length;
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
