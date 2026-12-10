#ifndef NANOPBCOMM_UART_OTA_SENDER_H
#define NANOPBCOMM_UART_OTA_SENDER_H

#include "../OtaSender.h"
#include "UartOta.h"
#include "UartTransport.h"
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <functional>

// Display side of the UART firmware update (protocol in UartOta.h). run() blocks the calling task until the
// controller has verified the image or the transfer failed; responses arrive on the transport's loop() thread.
class UartOtaSender : public OtaSender {
  public:
    static constexpr unsigned long RESPONSE_TIMEOUT_MS = 1500; // a chunk that crosses a 4 KB boundary waits on an erase
    static constexpr unsigned long END_TIMEOUT_MS = 10000;     // image verification reads back the whole partition
    static constexpr uint8_t MAX_RETRIES = 8;
    static constexpr size_t MAX_ANSWER = 200; // bytes of an answer that are kept; run()'s answers are RESPONSE_LEN

    // One answer on the OTA channel (UartOta.h): [cmd | 0x80][status][value u32] and whatever follows.
    struct Answer {
        uint16_t length = 0;
        uint8_t data[MAX_ANSWER] = {};
        uint8_t status() const { return data[1]; }
        uint32_t value() const { return gm_uart_ota::getU32(data + 2); }
    };

    // Where a transfer ended: the last request sent, its answer if one came, and the image offset it stood at.
    struct Result {
        uint8_t command = 0;
        bool answered = false;
        uint32_t offset = 0;
        Answer answer;
    };

    explicit UartOtaSender(UartTransport &transport) : _transport(transport) {}
    ~UartOtaSender() override;

    bool begin(); // hook the OTA channel; call once after the transport is set up. False: no memory, nothing is sent

    bool isLinkUp() const override { return _transport.isConnected(); }
    bool run(uint32_t size, const uint8_t md5[MD5_LEN], const ReadFn &read, const ProgressFn &progress) override;

    // run()'s requests (BEGIN, DATA, END) without its checks of the link first; `result` says where it ended.
    bool transfer(uint32_t size, const uint8_t md5[MD5_LEN], const ReadFn &read, const ProgressFn &progress, Result &result);

    // Send one request until an answer to its command arrives, at most 1 + `retries` times. For requests beyond run()'s.
    bool request(const uint8_t *data, size_t length, Answer &out, uint8_t retries = MAX_RETRIES,
                 unsigned long timeoutMs = RESPONSE_TIMEOUT_MS);

    void abort(); // drop the partial image

  private:
    UartTransport &_transport;
    QueueHandle_t _responses = nullptr;
    uint8_t _txBuf[gm_uart_ota::DATA_HEADER_LEN + gm_uart_ota::CHUNK_SIZE]{};

    void onData(const uint8_t *data, size_t length);

    static constexpr const char *LOG_TAG = "UartOtaSender";
};

#endif // NANOPBCOMM_UART_OTA_SENDER_H
