#pragma once

// Host stand-in for the MAX31855 library (RobTillaart/MAX31855_RT), for test_thermocouple_cutoff: the members that
// Max31855Thermocouple uses, with the status codes of the real header. Every chip returns the status and temperature the
// test has scripted, and counts its reads, so a test can see whether a pass read the chip at all.

#include <cstdint>

#define STATUS_OK 0x00
#define STATUS_OPEN_CIRCUIT 0x01

class MAX31855 {
  public:
    MAX31855(uint8_t, uint8_t, uint8_t) {}
    void begin() {}
    void setSPIspeed(uint32_t) {}
    uint8_t read() {
        ++reads;
        return nextStatus;
    }
    float getTemperature() { return nextTemperature; }

    static inline uint8_t nextStatus = STATUS_OK;
    static inline float nextTemperature = 0.0f;
    static inline int reads = 0;
};
