// Fork (#629): the I2C bus for the simulator's build of fork/wide/WideDriver.cpp. No chip answers on it: the touch comes
// from remote_screen::RemoteTouch, which the driver asks before its chip.
#pragma once

#include <cstddef>
#include <cstdint>

class TwoWire {
  public:
    bool begin(int = -1, int = -1) { return true; }
    void beginTransmission(uint8_t) {}
    size_t write(uint8_t) { return 1; }
    uint8_t endTransmission() { return 2; } // no acknowledge of the address
    uint8_t requestFrom(uint8_t, uint8_t) { return 0; }
    size_t readBytes(uint8_t *, size_t) { return 0; }
};

inline TwoWire Wire;
