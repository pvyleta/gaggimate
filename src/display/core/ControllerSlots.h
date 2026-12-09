#ifndef CONTROLLER_SLOTS_H
#define CONTROLLER_SLOTS_H

// SQ-02 stage 2 (STM32-PORT.md 13.9, owner decisions D1, D7, D8, D10): once after each module boot, bring the BlackPill to the
// controller build this module carries. Built with -DGM_CONTROLLER_SLOTS (env:display-headless-n16r8) and the two slot builds
// that scripts/build_controller_images.sh puts in src/display/controllerimages/ (embedded by
// scripts/embed_controller_images_pre.py). No button and no web UI change: it runs on its own, in its own task.
//
// 1. Wait for J1, ask INFO (UartOtaSlots.h). No answer: the controller has no update support; log it and stop.
// 2. planUpdate(): up to date, a rejected copy (never sent again), a confirmed copy in the free slot (ACTIVATE), or a transfer.
//    A transfer that would erase the only confirmed build (the current one still on trial) first switches back to that build
//    with ACTIVATE and plans again, so the transfer goes to the trial's slot.
// 3. The application acts only while the machine is idle; the module waits for Standby first (D1). The controller checks again.
//    The startup mode and the auto-wakeup's Brew wait until the check has decided (holdMode(), StartupModeHold.h, T-35), so at
//    start the machine is still in Standby.
// 4. ACTIVATE or BEGIN/DATA/END, with upstream's UartOtaSender timings, between ota:update:start and ota:update:end.
//    Refused as busy: plan and try again after a growing wait, for about two minutes (busyRetryDelayMs(), T-76). ACTIVATE
//    refused because the slot's activations are used up: send the build into that slot instead, once, and remember the slot
//    in the preferences, so that later starts neither ask again nor repeat a transfer that failed (activateStep(), T-76).
// 5. INFO every second until an application answers, which ends the check, then every 10 s for 5 minutes in all: log whether
//    the new slot confirmed itself or was rejected. If the bootloader answers instead, it waits after a failure: ABORT ends its
//    wait at once, and otherwise INFO pauses for longer than its 30 s give-up, so asking never keeps it there (followUpStep(),
//    T-37).
// Every step is logged with ESP_LOG and into the controller log served over Wi-Fi (ControllerLog, /api/controller/log).
#ifdef GM_CONTROLLER_SLOTS

#include <Arduino.h>
#include <atomic>
#include <display/core/StartupModeHold.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <mutex>
#include <uart/UartOtaSlots.h>
#include <uart/UartTransport.h>

class Controller;

class ControllerSlots {
  public:
    static ControllerSlots &instance();

    // Once, after Controller::setup() (src/display/main.cpp). Starts the task; returns at once.
    void start(Controller &controller);

    // T-35: for a mode that the module chooses on its own (the startup mode, the auto-wakeup's Brew). True if the mode waits
    // for the start-up check to decide, and loop() switches to it then; false if the caller switches to it now.
    bool holdMode(int mode);

    // From the Arduino loop (src/display/main.cpp), the task that applies the startup mode: switches to a held mode once the
    // check has decided or StartupModeHold::LIMIT_MS has passed.
    void loop();

  private:
    ControllerSlots() = default;

    enum class Phase : uint8_t {
        Off,        // no check runs: built without the images, or the task did not start
        Checking,   // from start() until the check decides, or until it sends ACTIVATE or BEGIN
        Installing, // from then until the controller's application answers again: the link drops on the controller's resets
        Done,
    };

    struct Answer {
        uint16_t length;
        uint8_t data[gm_uart_ota::INFO_RESPONSE_LEN];
    };

    // How an install step ended (T-76).
    enum class Outcome : uint8_t {
        Done,             // the controller took it
        Busy,             // the application refused: the machine is not idle. Nothing changed; try again
        NoActivationLeft, // ACTIVATE refused: the slot's activation pairs are used up. The bootloader waits
        Failed,           // anything else; the follow-up shows what runs
    };

    // UartOtaSender's numbers (lib/NanoPbComm/src/uart/UartOtaSender.h), so the bootloader sees the timing it was designed for.
    static constexpr unsigned long RESPONSE_TIMEOUT_MS = 1500;
    static constexpr unsigned long END_TIMEOUT_MS = 10000;
    static constexpr uint8_t ATTEMPTS = 1 + 8;
    static constexpr uint8_t INFO_ATTEMPTS = 3; // an application without slot support stays silent
    static constexpr unsigned long FOLLOW_UP_INTERVAL_MS = 10000;
    static constexpr unsigned long RESTART_POLL_MS = 1000; // until the application answers after its restart (T-35)
    static constexpr unsigned long FOLLOW_UP_MS = 5 * 60 * 1000;
    // T-37: no INFO for this long once a bootloader that waits would not leave on ABORT. Longer than its 30 s give-up after the
    // last request (GIVE_UP_MS in src/stm32_bootloader/boot_update.cpp), with room for its clock: on the HSI fallback it runs up
    // to 8 % slow (STM32-PORT.md 13.1).
    static constexpr unsigned long BOOTLOADER_PAUSE_MS = 40000;

    Controller *_controller = nullptr;
    std::atomic<Phase> _phase{Phase::Off};
    std::mutex _holdLock; // _hold is used from the Arduino loop, the logic task and the web server
    StartupModeHold _hold;
    UartTransport *_uart = nullptr;
    QueueHandle_t _answers = nullptr;
    uint8_t _tx[gm_uart_ota::DATA_HEADER_LEN + gm_uart_ota::CHUNK_SIZE]{};
    gm_uart_ota::SpentSlot _spent; // only the task uses it; kept in the preferences (T-76)

    static void taskFn(void *arg);
    bool checking() const;
    void decided();
    void dropHeld(const char *why);
    void run();
    bool machineIdle() const;
    bool info(gm_uart_ota::InfoAnswer &out);
    bool transact(const uint8_t *request, size_t length, unsigned long timeoutMs, uint8_t attempts, Answer &out);
    bool nextPlan(const uint8_t bundled[gm_uart_ota::SLOT_COUNT][gm_uart_ota::MD5_LEN], gm_uart_ota::InfoAnswer &state,
                  gm_uart_ota::Plan &plan, bool retry);
    bool afterBusy(uint8_t &refusals);
    Outcome revert(uint8_t slot, const gm_uart_ota::InfoAnswer &state);
    Outcome activate(uint8_t slot, const uint8_t md5[gm_uart_ota::MD5_LEN], uint8_t who);
    Outcome activateOrSend(uint8_t slot, const gm_uart_ota::InfoAnswer &state, gm_uart_ota::ActivateStep step);
    Outcome send(uint8_t slot, uint8_t who);
    void loadSpent();
    void saveSpent();
    void forgetSpent();
    void sendAbort();
    void followUp(uint8_t slot);
    void onData(const uint8_t *data, size_t length);
    void note(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
};

#endif // GM_CONTROLLER_SLOTS
#endif // CONTROLLER_SLOTS_H
