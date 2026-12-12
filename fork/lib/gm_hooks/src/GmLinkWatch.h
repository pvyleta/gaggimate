// The link-loss stop's steps on state that other tasks change (GaggiMateController::loop(), handlePing() and
// handlePingTimeout(); faults-and-watchdog.md 1.1), here so that the host tests can drive them (test/fork/test_link_watch).
// The link's dispatch task (GmDispatch) sets the last ping time and clears the timeout, the loop task checks the time and
// raises the timeout, and the thermocouple task latches its fault in the same error state at any moment.
#ifndef GM_LINK_WATCH_H
#define GM_LINK_WATCH_H

#include <stddef.h>

namespace link_watch {

// True once more than limitSeconds whole seconds have passed since the last message from the module. The difference of the
// two times is right across millis()'s wrap after 49.7 days, where comparing the times is not. The last ping time is read
// before the clock: read after it, a ping that lands in between is newer than the clock's reading, and the difference wraps
// to a huge age that would stop the machine for nothing.
template <typename LastPing, typename Clock> bool timedOut(const LastPing &lastPing, Clock clock, double limitSeconds) {
    const unsigned long ping = lastPing.load();
    const unsigned long now = clock();
    return (now - ping) / 1000 > limitSeconds;
}

// Each changes the error in one step and only from the one state, so that a fault another task latches meanwhile stays.
// True if it changed it.
template <typename Error> bool raiseTimeout(Error &error, size_t none, size_t timeout) {
    return error.compare_exchange_strong(none, timeout);
}
template <typename Error> bool clearTimeout(Error &error, size_t timeout, size_t none) {
    return error.compare_exchange_strong(timeout, none);
}

} // namespace link_watch

#endif // GM_LINK_WATCH_H
