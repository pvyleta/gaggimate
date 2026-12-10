// The two steps of the display link's set-up that Arduino-ESP32 and STM32duino do differently. They are functions here, not
// stand-ins in the STM32 shim, because GaggiMateServer calls them as members of the port, which a shim cannot add to.
#ifndef GM_UART_PORT_H
#define GM_UART_PORT_H

#include <Arduino.h>
#include <utility>

// Both take the caller's members by reference, so that outside the STM32 build they compile to what upstream's own lines did.

// Opens the port on the given pins, with buffers of the given sizes.
inline void gmUartBegin(HardwareSerial *const &port, const uint32_t &baud, const uint8_t &rxPin, const uint8_t &txPin,
                        size_t rxBuffer, size_t txBuffer) {
#ifdef GM_PLATFORM_STM32
    // STM32duino sizes the buffers at build time (SERIAL_RX_BUFFER_SIZE) and takes the pins before begin().
    // STM32 core 3: HardwareSerial is ArduinoCore-API's abstract base, the pin setters are on the concrete Uart.
    (void)rxBuffer;
    (void)txBuffer;
    static_cast<Uart *>(port)->setRx(rxPin);
    static_cast<Uart *>(port)->setTx(txPin);
    port->begin(baud, SERIAL_8N1);
#else
    port->setRxBufferSize(rxBuffer);
    port->setTxBufferSize(txBuffer);
    port->begin(baud, SERIAL_8N1, rxPin, txPin);
#endif
}

// Calls `callback` when bytes arrive. STM32duino has no such callback, so there the caller's task has to poll.
template <class Callback> inline void gmUartOnReceive(HardwareSerial *const &port, Callback &&callback) {
#ifdef GM_PLATFORM_STM32
    (void)port;
    (void)callback;
#else
    port->onReceive(std::forward<Callback>(callback));
#endif
}

#endif // GM_UART_PORT_H
