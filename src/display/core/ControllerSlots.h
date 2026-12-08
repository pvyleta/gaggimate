#ifndef CONTROLLER_SLOTS_H
#define CONTROLLER_SLOTS_H

// SQ-02 stage 2 (STM32-PORT.md 13.9, owner decisions D1, D7, D8, D10): once after each module boot, bring the BlackPill to the
// controller build this module carries. Built with -DGM_CONTROLLER_SLOTS (env:display-headless-n16r8) and the two slot builds
// that scripts/build_controller_images.sh puts in src/display/controllerimages/ (embedded by
// scripts/embed_controller_images_pre.py). No button and no web UI change: it runs on its own, in its own task.
//
// 1. Wait for J1, ask INFO (UartOtaSlots.h). No answer: the controller has no update support; log it and stop.
// 2. planUpdate(): up to date, a rejected copy (never sent again), a confirmed copy in the free slot (ACTIVATE), or a transfer.
// 3. The application acts only while the machine is idle; the module waits for Standby first (D1). The controller checks again.
// 4. ACTIVATE or BEGIN/DATA/END, with upstream's UartOtaSender timings, between ota:update:start and ota:update:end.
// 5. INFO every 10 s for 5 minutes: log whether the new slot confirmed itself or was rejected.
// Every step is logged with ESP_LOG and into the controller log served over Wi-Fi (ControllerLog, /api/controller/log).
#ifdef GM_CONTROLLER_SLOTS

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <uart/UartOtaSlots.h>
#include <uart/UartTransport.h>

class Controller;

class ControllerSlots {
  public:
    static ControllerSlots &instance();

    // Once, after Controller::setup() (src/display/main.cpp). Starts the task; returns at once.
    void start(Controller &controller);

  private:
    ControllerSlots() = default;

    struct Answer {
        uint16_t length;
        uint8_t data[gm_uart_ota::INFO_RESPONSE_LEN];
    };

    // UartOtaSender's numbers (lib/NanoPbComm/src/uart/UartOtaSender.h), so the bootloader sees the timing it was designed for.
    static constexpr unsigned long RESPONSE_TIMEOUT_MS = 1500;
    static constexpr unsigned long END_TIMEOUT_MS = 10000;
    static constexpr uint8_t ATTEMPTS = 1 + 8;
    static constexpr uint8_t INFO_ATTEMPTS = 3; // an application without slot support stays silent
    static constexpr unsigned long FOLLOW_UP_INTERVAL_MS = 10000;
    static constexpr unsigned long FOLLOW_UP_MS = 5 * 60 * 1000;

    Controller *_controller = nullptr;
    UartTransport *_uart = nullptr;
    QueueHandle_t _answers = nullptr;
    uint8_t _tx[gm_uart_ota::DATA_HEADER_LEN + gm_uart_ota::CHUNK_SIZE]{};

    static void taskFn(void *arg);
    void run();
    bool machineIdle() const;
    bool info(gm_uart_ota::InfoAnswer &out);
    bool transact(const uint8_t *request, size_t length, unsigned long timeoutMs, uint8_t attempts, Answer &out);
    bool activate(uint8_t slot);
    bool send(uint8_t slot);
    void sendAbort();
    void followUp(uint8_t slot);
    void onData(const uint8_t *data, size_t length);
    void note(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
};

#endif // GM_CONTROLLER_SLOTS
#endif // CONTROLLER_SLOTS_H
