// The simulator's J1: the firmware's real UartTransport on both ends of an in-memory wire, and a stand-in for the BlackPill
// on the far one. It starts with an older build in slot A, so the module's controller update at start sends its build into
// slot B (fork/display/ControllerSlots.cpp), and it sends its log once subscribed (fork/display/ControllerLog.cpp). It is no
// model of the controller's update code: fork/sim-stm32 tests that one.
#pragma once

#include <Arduino.h>
#include <UartOtaSlots.h>
#include <deque>
#include <string>
#include <uart/UartTransport.h>

class SimPipeStream : public Stream {
  public:
    SimPipeStream(std::deque<uint8_t> &rx, std::deque<uint8_t> &tx) : _rx(rx), _tx(tx) {}
    int available() override { return static_cast<int>(_rx.size()); }
    int read() override;
    int peek() override { return _rx.empty() ? -1 : _rx.front(); }
    size_t write(uint8_t byte) override;
    size_t write(const uint8_t *data, size_t length) override;

  private:
    std::deque<uint8_t> &_rx;
    std::deque<uint8_t> &_tx;
};

class SimJ1 {
  public:
    SimJ1();
    UartTransport &module() { return _module; }
    void loop(); // both ends

  private:
    void onOta(const uint8_t *data, size_t length);
    void onLog(const uint8_t *data, size_t length);
    void bootloader(const uint8_t *data, size_t length);
    void answer(uint8_t cmd, uint8_t status, uint32_t value);
    void answerInfo();
    void log(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
    void sendLog();

    std::deque<uint8_t> _toController;
    std::deque<uint8_t> _toModule;
    SimPipeStream _moduleWire{_toModule, _toController};
    SimPipeStream _controllerWire{_toController, _toModule};
    UartTransport _module{_moduleWire};
    UartTransport _controller{_controllerWire};

    gm_uart_ota::InfoAnswer _info;
    uint32_t _size = 0;
    uint32_t _offset = 0;
    uint8_t _md5[gm_uart_ota::MD5_LEN] = {};
    uint32_t _trialSince = 0; // 0: no trial runs

    std::string _log; // not sent yet
    bool _subscribed = false;
    uint16_t _logSeq = 0;
    uint32_t _logSentAt = 0;
};
