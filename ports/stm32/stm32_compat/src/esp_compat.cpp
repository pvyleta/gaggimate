// STM32 port: out-of-line parts of esp_compat.h: the log with its burst backlog, the yield() override, and the ESP and Wire1
// objects.
#include "esp_compat.h"

#include "gm_log_backlog_logic.h"
#include "gm_remote_log.h"
#include "gm_usb_log.h"
#ifdef USBCON
#include <cdc_queue.h> // CDC_TRANSMIT_QUEUE_BUFFER_SIZE
#endif

GmEsp ESP;
GmTwoWire gm_Wire1;

// Replaces the core's empty weak yield(). The core's delay() loops on it until the time is up, so each pass sleeps one tick
// instead of spinning. From an interrupt, or before the scheduler runs, it stays a no-op like the original.
extern "C" void yield(void) {
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && __get_IPSR() == 0)
        vTaskDelay(1);
}

// newlib's stdio needs a _write to link. The core's weak one (Print.cpp) sends stdout and stderr to the debug UART with a
// polled, blocking write, and is linked only when something calls a Print member such as Serial.println(); the log does not
// (gm_usb_try_write queues bytes directly). Nothing in the controller prints to stdout, but a write there would wait on a UART
// and, in this build, could disturb the display link. This strong definition replaces the core's and discards the output.
extern "C" int _write(int, char *, int length) { return length; }

namespace {

// The longest log text, NUL included; gm_log adds CR LF after it. A line this long plus CR LF must fit the empty transmit queue,
// or it could never be written (the env raises the queue to 4 packets for this, see platformio.ini).
constexpr size_t kLogTextBytes = 192;
std::atomic<uint32_t> logDropped{0};

#ifdef USBCON
static_assert(CDC_TRANSMIT_QUEUE_BUFFER_SIZE - 1 >= kLogTextBytes + 2, "raise CDC_TRANSMIT_QUEUE_BUFFER_PACKET_NUMBER");
#endif

// The burst backlog (esp_compat.h). Only the owning task touches `backlog` and `burstOpen`; other tasks only read the owner to
// see that it is not them. The `S` dump of the V3 config is 26 lines, at most about 1.4 KB with the longest numbers (2,048 B
// also holds the 31 lines of a dual-boiler config).
constexpr size_t kBacklogBytes = 2048;
gm_usb_log::Backlog<kBacklogBytes> backlog;
std::atomic<TaskHandle_t> backlogOwner{nullptr};
bool burstOpen = false;

// True in the owning task only; never in an interrupt, which may have interrupted the owner.
bool callerOwnsBacklog() {
    const TaskHandle_t owner = backlogOwner.load(std::memory_order_relaxed);
    return owner != nullptr && __get_IPSR() == 0 && xTaskGetCurrentTaskHandle() == owner;
}

} // namespace

void gm_log_burst_begin() {
    if (__get_IPSR() != 0 || xTaskGetSchedulerState() != taskSCHEDULER_RUNNING)
        return;
    TaskHandle_t owner = nullptr;
    if (backlogOwner.compare_exchange_strong(owner, xTaskGetCurrentTaskHandle(), std::memory_order_relaxed) ||
        owner == xTaskGetCurrentTaskHandle())
        burstOpen = true; // else another task's burst is still being sent: this one's lines go out directly
}

void gm_log_burst_end() {
    if (callerOwnsBacklog())
        burstOpen = false; // what is in the backlog still goes out; the task stays the owner until it is empty
}

void gm_log_burst_send() {
    if (!callerOwnsBacklog())
        return;
    const char *line = nullptr;
    size_t length;
    while ((length = backlog.front(line)) != 0) {
        const gm_usb_log::Verdict verdict = gm_usb_try_write(reinterpret_cast<const uint8_t *>(line), length);
        if (verdict == gm_usb_log::Verdict::NoRoom)
            return; // the rest at the next pass
        if (verdict == gm_usb_log::Verdict::NoHost) {
            backlog.clear(); // the terminal closed: nobody to send the rest to (not counted, like any line with no host)
            break;
        }
        backlog.pop(length);
    }
    if (!burstOpen)
        backlogOwner.store(nullptr, std::memory_order_relaxed); // empty: the task's lines go out directly again
}

uint32_t gm_log_dropped() { return logDropped.load(std::memory_order_relaxed); }

gm_usb_log::Verdict gm_usb_try_write(const uint8_t *data, size_t length) {
    // taskENTER_CRITICAL_FROM_ISR (portSET_INTERRUPT_MASK_FROM_ISR) is a plain save-and-raise of BASEPRI: unlike
    // taskENTER_CRITICAL it has no nesting count and no "not from an interrupt" assertion, so this works from a task, an
    // interrupt or before the scheduler starts.
    const UBaseType_t saved = taskENTER_CRITICAL_FROM_ISR();
#ifdef USBCON
    const bool hostOpen = Serial.dtr(); // true only while a terminal has the port open
#else
    const bool hostOpen = true;
#endif
    const gm_usb_log::Verdict verdict = gm_usb_log::judge(hostOpen, Serial.availableForWrite(), length);
    if (verdict == gm_usb_log::Verdict::Fits)
        Serial.write(data, length); // all of it fits, so USBSerial::write() copies it in one pass and does not spin
    taskEXIT_CRITICAL_FROM_ISR(saved);
    return verdict;
}

void gm_log(char level, const char *tag, const char *fmt, ...) {
    // The log goes to the USB CDC port, and the control tasks call this, so it must never wait for the host: a line is queued
    // only if the transmit queue has room for all of it, else it is dropped and counted (gm_usb_try_write). With no terminal
    // open nothing is formatted at all. (`if (!Serial)` would do the same as dtr() but USBSerial::operator bool() sleeps 10 ms on
    // every call.) The line and its CR LF go out in one write, so lines from two tasks cannot interleave either.
    // With GM_REMOTE_LOG every line is also put into the ring the module is sent from (docs/fork/STM32-PORT.md 12), host or
    // not, so it is always formatted.
#ifdef USBCON
    const bool usbHost = Serial.dtr();
#else
    const bool usbHost = true;
#endif
#ifndef GM_REMOTE_LOG
    if (!usbHost)
        return;
#endif
    char line[kLogTextBytes + 2];
    int used = snprintf(line, kLogTextBytes, "[%lu][%c][%s] ", static_cast<unsigned long>(millis()), level, tag);
    if (used < 0 || used >= static_cast<int>(kLogTextBytes))
        return;
    va_list args;
    va_start(args, fmt);
    const int more = vsnprintf(line + used, kLogTextBytes - used, fmt, args);
    va_end(args);
    const size_t length = gm_usb_log::finishLine(line, sizeof(line), more < 0 ? used : used + more);
    if (length == 0)
        return;
#ifdef GM_REMOTE_LOG
    gm_remote_log_append(line, length);
    if (!usbHost)
        return;
#endif
    if (callerOwnsBacklog() && (burstOpen || !backlog.empty())) {
        if (!backlog.append(line, length)) // a burst, or a line behind one; gm_log_burst_send() sends it
            logDropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (gm_usb_try_write(reinterpret_cast<const uint8_t *>(line), length) == gm_usb_log::Verdict::NoRoom)
        logDropped.fetch_add(1, std::memory_order_relaxed);
}
