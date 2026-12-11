// STM32 port: why the controller last stopped, kept across the reset, and why the chip last reset, reported over USB CDC and to
// the module's log. What the report lines mean: faults-and-watchdog.md 5. Rules and format: gm_postmortem_logic.h.
//
// The record lives in the RTC backup registers BKP0R to BKP16R. They are in the backup domain, which a system reset (the
// independent watchdog, a software reset, the NRST pin, a brown-out) does not touch; only a backup-domain reset clears them
// (both VDD and VBAT gone, or the BDRST bit). Nothing else in this build uses them (the core writes one only for the HID
// bootloader, which this build does not use). A RAM .noinit section would also survive a watchdog reset, but the variant's
// linker script has none and the heap starts right after .bss. Writing them needs the PWR clock and the DBP bit, nothing else on
// the F4 (the RTC clock is not needed).
#ifdef GM_PLATFORM_STM32

#include <Arduino.h>
#include <gm_backup.h>
#include <gm_failsafe.h>
#include <gm_postmortem.h>
#include <gm_remote_log.h>
#include <gm_tasks.h>
#include <gm_usb_log.h>
#include <stddef.h>

namespace pm = gm_postmortem;

static_assert(pm::RESET_BOR == RCC_CSR_BORRSTF && pm::RESET_PIN == RCC_CSR_PINRSTF && pm::RESET_POR == RCC_CSR_PORRSTF &&
                  pm::RESET_SOFTWARE == RCC_CSR_SFTRSTF && pm::RESET_IWDG == RCC_CSR_IWDGRSTF &&
                  pm::RESET_WWDG == RCC_CSR_WWDGRSTF && pm::RESET_LOW_POWER == RCC_CSR_LPWRRSTF,
              "the RCC_CSR reset flags are not where gm_postmortem_logic.h expects them");
static_assert(offsetof(RTC_TypeDef, BKP19R) - offsetof(RTC_TypeDef, BKP0R) == 19u * 4u, "backup registers not consecutive");
static_assert(pm::WORDS <= 20, "the record needs more than the F411's 20 backup registers");
#ifdef GM_STM32_SLOTS
// BKP17R to BKP19R belong to the bootloader (firmware-update.md 5.2).
static_assert(pm::WORDS <= 17, "the record runs into BKP17R, the bootloader's mode word");
#endif

namespace {

volatile uint32_t *backup() { return &RTC->BKP0R; }

// Taken at boot, read by the reporting task only.
uint32_t resetFlags = 0;
uint32_t snapshot[pm::WORDS];
bool haveRecord = false;

// ---- Reporting -------------------------------------------------------------------------------------------------------------
constexpr uint32_t kPollMs = 100;
char lineBuffer[pm::MAX_TEXT + 3]; // text, CR LF and the NUL of Line; used by the reporting task only

void markSeen() {
    taskENTER_CRITICAL(); // a few register writes; a stop cannot come in between and be overwritten
    gm_backup_unlock();
    pm::markSeen(backup());
    gm_backup_lock();
    taskEXIT_CRITICAL();
}

// Sends the lines `pacer` says are due while `open()` says there is a reader. `send` returns false if a line found no room:
// that line is tried again at the next poll. The first time the stop line is sent, the record is marked seen.
template <class Open, class Send> void sendReport(pm::Pacer &pacer, const uint32_t *record, bool &seen, Open open, Send send) {
    const uint8_t lines = pm::lineCount(record);
    while (pacer.poll(open(), lines)) {
        pm::Line line(lineBuffer, pm::MAX_TEXT + 1);
        pm::formatLine(line, pacer.next(), millis(), resetFlags, record);
        size_t length = line.size();
        lineBuffer[length++] = '\r';
        lineBuffer[length++] = '\n';
        if (!send(lineBuffer, length))
            break;
        if (record != nullptr && pacer.next() == 1 && !seen) {
            markSeen();
            seen = true;
        }
        pacer.written();
    }
}

// Not checked by the task watchdog. Polls the port every 100 ms; each time a terminal opens it, sends the report a
// line at a time, each only if the whole line fits the transmit queue (gm_usb_try_write); a line that does not fit is tried
// again at the next poll. With GM_REMOTE_LOG it also puts the whole report into the module's ring each time the module
// subscribes (the ring takes every line at once). The first time the stop line is queued to either, the record is marked seen.
void reporterTask(void *) {
    const uint32_t *record = haveRecord ? snapshot : nullptr;
    pm::Pacer pacer;
#ifdef GM_REMOTE_LOG
    pm::Pacer remotePacer; // the same report to the module, each time it subscribes
#endif
    bool seen = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(kPollMs));
#ifdef GM_REMOTE_LOG
        sendReport(
            remotePacer, record, seen, [] { return gm_remote_log_subscribed(); },
            [](const char *text, size_t length) {
                gm_remote_log_append(text, length); // the ring never refuses a line
                return true;
            });
#endif
        sendReport(
            pacer, record, seen, [] { return static_cast<bool>(Serial.dtr()); },
            // No room: again at the next poll. The port closed: poll() starts over when a terminal opens it.
            [](const char *text, size_t length) {
                return gm_usb_try_write(reinterpret_cast<const uint8_t *>(text), length) == gm_usb_log::Verdict::Fits;
            });
    }
}

} // namespace

void gm_postmortem_record(const pm::Stop &stop) {
    gm_backup_unlock(); // left unlocked: nothing runs after the stop but its spin
    pm::record(backup(), stop);
}

void gm_postmortem_boot() {
    resetFlags = RCC->CSR & pm::RESET_FLAGS;
    RCC->CSR |= RCC_CSR_RMVF; // cleared, so the next boot sees only its own cause
    gm_backup_unlock();
#ifdef GM_STM32_SLOTS
    // The bootloader read RCC_CSR and cleared it, and left what it read in BKP18R with the complement in BKP19R
    // (firmware-update.md 5.2). Taken once and zeroed. Without a matching pair (no bootloader), RCC_CSR as read above.
    const uint32_t handed = RTC->BKP18R;
    if (RTC->BKP19R == ~handed) {
        resetFlags = handed & pm::RESET_FLAGS;
        RTC->BKP18R = 0;
        RTC->BKP19R = 0;
    }
#endif
    haveRecord = pm::onBoot(backup());
    if (haveRecord) {
        for (uint8_t i = 0; i < pm::WORDS; ++i)
            snapshot[i] = backup()[i];
    }
    gm_backup_lock();
}

bool gm_postmortem_found_record() { return haveRecord; }

void gm_postmortem_start() {
    if (!gm_tasks::create(gm_tasks::POSTMORTEM, reporterTask))
        gm_failsafe_stop(GM_FAULT_MALLOC); // out of memory, as vApplicationMallocFailedHook treats it
}

#endif // GM_PLATFORM_STM32
