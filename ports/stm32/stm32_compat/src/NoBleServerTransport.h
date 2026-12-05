#pragma once
// STM32 spike: GaggiMateServer builds a BLE transport next to the UART one. The F411 has no radio, so this stands in for
// BleServerTransport with the same calls and a link that is never up. LinkSelector then always carries the UART session.
#include <Arduino.h>
#include <Transport.h>
#include <cstdint>

class BleServerTransport : public Transport {
  public:
    void init(const String &, bool = false) {}
    void startAdvertising() {}
    void setAdvertisingEnabled(bool) {}
    void setInfo(const String &) {}
    bool send(const uint8_t *, size_t) override { return false; }
    bool isConnected() const override { return false; }
    // Nothing to limit: LinkSelector takes the smallest of its links while none is active, which is then the UART's.
    size_t maxDatagram() const override { return SIZE_MAX; }
    bool isUpdating() const { return false; }
    void disconnect() {}
    void clearBonds() {}
};
