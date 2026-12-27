#ifndef START_SCREEN_H
#define START_SCREEN_H

#include <cstdint>

// How long the drinks UI's start screen stays and how full its cup is (#547): from power-on until what follows, the
// Welcome, standby or the drinks, can show complete. Pure, no Arduino: test/fork/test_start_screen.
namespace start_screen {

constexpr uint32_t kCheckMs = 10u * 1000u;   // for the controller's update check to decide, once the controller answers
constexpr uint32_t kRestartMs = 20u * 1000u; // for the controller to answer again after its update
constexpr uint32_t kClockMs = 20u * 1000u;   // for the time from the internet: one lost request is repeated after 15 s
constexpr uint32_t kSettleMs = 300;          // the startup mode's screen follows the last step, and the cup fills up

struct Input {
    bool ready = false;    // the controller answers and can run
    bool noAnswer = false; // it did not answer in time, or stopped answering
    bool fault = false;    // it reports an error: that has a screen of its own
    bool updating = false; // it is being updated
    bool checking = false; // whether it needs an update is not decided yet, or the startup mode still waits for that
    bool busy = false;     // something runs already, such as a shot from the brew switch or an autotune
    bool network = false;  // on the home Wi-Fi, or the display's own network is open
    bool welcome = false;  // the Welcome follows, whose QR code needs the network
    bool noClock = false;  // standby follows, and the time it shows is still to come
};

class Tracker {
  public:
    // Whether the start screen shows. Once it has ended it stays away until the next start.
    bool update(uint32_t nowMs, const Input &in) {
        if (_done)
            return false;
        if (in.ready || in.updating)
            _answered = true;
        if (in.network)
            _network = true;
        if (in.fault || in.busy) {
            _done = true;
            return false;
        }
        if (waits(nowMs, in)) {
            _settling = false;
            return true;
        }
        if (!_settling) {
            _settling = true;
            _settledMs = nowMs;
        }
        _done = nowMs - _settledMs >= kSettleMs;
        return !_done;
    }

    // Of the cup's three parts: the display, the network, the controller.
    int parts() const { return 1 + (_network ? 1 : 0) + (_answered ? 1 : 0); }
    // The controller is being updated, or comes back from it.
    bool updating() const { return _updating; }
    // Only the time is missing: the machine can be used.
    bool waitsForClock() const { return !_done && _clockOnly; }

  private:
    bool waits(uint32_t nowMs, const Input &in) {
        _clockOnly = false;
        if (waitsForController(nowMs, in))
            return true;
        if (in.welcome && !in.network) {
            _updating = false;
            return true;
        }
        if (!in.ready || !in.noClock)
            return false;
        if (!_clockStarted) {
            _clockStarted = true;
            _clockMs = nowMs;
        }
        _clockOnly = nowMs - _clockMs < kClockMs;
        if (_clockOnly)
            _updating = false;
        return _clockOnly;
    }

    bool waitsForController(uint32_t nowMs, const Input &in) {
        if (in.updating) {
            _updated = _updating = true;
            _updatedMs = nowMs;
            _checkStarted = false;
            return true;
        }
        if (!in.ready) {
            if (_updated)
                return nowMs - _updatedMs < kRestartMs;
            return !in.noAnswer;
        }
        if (!_checkStarted) {
            _checkStarted = true;
            _checkMs = nowMs;
        }
        return in.checking && nowMs - _checkMs < kCheckMs;
    }

    bool _done = false;
    bool _answered = false;
    bool _network = false;
    bool _updated = false;
    bool _updating = false;
    bool _checkStarted = false;
    bool _clockStarted = false;
    bool _clockOnly = false;
    bool _settling = false;
    uint32_t _updatedMs = 0;
    uint32_t _checkMs = 0;
    uint32_t _clockMs = 0;
    uint32_t _settledMs = 0;
};

} // namespace start_screen

#endif // START_SCREEN_H
