#pragma once
// STM32 port: stand-in for Arduino-ESP32's Update (OTA) class. It refuses every update, because the running application
// never writes its own flash for an update. The controller is updated through the bootloader over J1 (fork/docs/STM32-PORT.md
// 13.6, fork/docs/RELEASES.md section 1).
#include <cstddef>
#include <cstdint>

#ifndef U_FLASH
#define U_FLASH 0
#endif

class UpdateClass {
  public:
    bool begin(size_t size = 0, int command = U_FLASH) {
        (void)size;
        (void)command;
        return false;
    }
    void setMD5(const char *) {}
    size_t write(uint8_t *, size_t) { return 0; }
    bool end(bool evenIfRemaining = false) {
        (void)evenIfRemaining;
        return false;
    }
    void abort() {}
    bool isRunning() const { return false; }
    uint8_t getError() const { return 1; }
    const char *errorString() const { return "firmware update is not supported on the STM32 build"; }
};

inline UpdateClass Update;
