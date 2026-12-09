#ifndef BUTTONHANDLER_H
#define BUTTONHANDLER_H

#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

#ifdef GM_SWITCH_RESYNC
#include "SwitchResync.h"
#endif

// Turns raw press/release edges from the controller board into button actions
class ButtonHandler {
  public:
    static constexpr uint8_t BUTTON_COUNT = 3;
    static constexpr uint8_t COMBO_BUTTON = 2; // index reported for brew + steam together
    static constexpr unsigned long LONG_PRESS_MS = 400;
    static constexpr unsigned long COMBO_WINDOW_MS = 200;

    enum class Event {
        PRESS,          // latching switch flipped on
        RELEASE,        // latching switch flipped off
        CLICK,          // momentary: normal action (on release, or on press when clickOnPress is set)
        LONG_PRESS,     // momentary: held for LONG_PRESS_MS
        CLICK_END,      // momentary: released after a click that fired on press
        LONG_PRESS_END, // momentary: released after a long press
#ifdef GM_SWITCH_RESYNC
        FOUND_ON, // latching switch already on when the controller link came up: take the state, no action (SwitchResync.h)
#endif
    };

    struct Config {
        bool momentary = false;               // push buttons instead of latching switches
        bool combo = false;                   // detect brew + steam as COMBO_BUTTON
        bool longPress[BUTTON_COUNT] = {};    // a long-press action is configured for this button
        bool clickOnPress[BUTTON_COUNT] = {}; // fire CLICK on press instead of release
    };

    using Callback = std::function<void(uint8_t index, Event event)>;

    void setCallback(Callback cb) { callback = std::move(cb); }
    void setConfig(const Config &cfg);
    // Raw edge from the controller (index 0 = brew, 1 = steam). Safe to call from any task.
    void onRawState(uint8_t index, bool pressed, unsigned long now);
    // Emits deferred presses and long presses; call frequently (every ~50 ms).
    void loop(unsigned long now);
#ifdef GM_SWITCH_RESYNC
    // The controller link came up: a latching switch reported on next may be the controller's start, not a flip (L-194).
    void onLinkUp(unsigned long now);
#endif

  private:
    struct Pending {
        uint8_t index;
        Event event;
    };
    struct State {
        bool logical = false;  // press delivered and not yet released
        bool pending = false;  // raw press held back for the combo window
        bool consumed = false; // raw release belongs to a combo, do not deliver
        bool longFired = false;
        bool clickFired = false;
        unsigned long pressedAt = 0;
    };

    void press(uint8_t index, unsigned long now, std::vector<Pending> &out);
    void release(uint8_t index, std::vector<Pending> &out);
    void emit(const std::vector<Pending> &events);
#ifdef GM_SWITCH_RESYNC
    bool resyncReport(uint8_t index, bool pressed, unsigned long now);
#endif

    std::mutex mutex;
    Config config;
    Callback callback;
    State state[BUTTON_COUNT];
    bool comboActive = false;
#ifdef GM_SWITCH_RESYNC
    SwitchResync resync;
#endif
};

#endif // BUTTONHANDLER_H
