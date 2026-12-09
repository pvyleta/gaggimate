#include "ButtonHandler.h"

void ButtonHandler::setConfig(const Config &cfg) {
    std::lock_guard<std::mutex> guard(mutex);
    config = cfg;
}

void ButtonHandler::onRawState(uint8_t index, bool pressed, unsigned long now) {
    if (index >= BUTTON_COUNT)
        return;
#ifdef GM_SWITCH_RESYNC
    if (resyncReport(index, pressed, now))
        return;
#endif
    std::vector<Pending> events;
    {
        std::lock_guard<std::mutex> guard(mutex);
        State &s = state[index];
        const bool comboCandidate = config.combo && index < COMBO_BUTTON;
        if (pressed) {
            if (comboCandidate) {
                State &other = state[1 - index];
                if (other.pending) { // both edges inside the window: one virtual third button
                    other.pending = false;
                    s.consumed = other.consumed = true;
                    comboActive = true;
                    press(COMBO_BUTTON, now, events);
                } else {
                    s.pending = true; // hold back until the window passes (see loop)
                    s.pressedAt = now;
                }
            } else {
                press(index, now, events);
            }
        } else if (s.pending) { // tap shorter than the window: deliver both edges now
            s.pending = false;
            press(index, now, events);
            release(index, events);
        } else if (s.consumed) { // first release ends the combo, the other one is swallowed
            s.consumed = false;
            if (comboActive) {
                comboActive = false;
                release(COMBO_BUTTON, events);
            }
        } else {
            release(index, events);
        }
    }
    emit(events);
}

void ButtonHandler::loop(unsigned long now) {
    std::vector<Pending> events;
    {
        std::lock_guard<std::mutex> guard(mutex);
        for (uint8_t i = 0; i < BUTTON_COUNT; i++) {
            State &s = state[i];
            if (s.pending && now - s.pressedAt >= COMBO_WINDOW_MS) {
                s.pending = false;
                press(i, s.pressedAt, events);
            }
            if (s.logical && config.momentary && config.longPress[i] && !s.longFired && !s.clickFired &&
                now - s.pressedAt >= LONG_PRESS_MS) {
                s.longFired = true;
                events.push_back({i, Event::LONG_PRESS});
            }
        }
    }
    emit(events);
}

void ButtonHandler::press(uint8_t index, unsigned long now, std::vector<Pending> &out) {
    State &s = state[index];
    s.logical = true;
    s.pressedAt = now;
    s.longFired = false;
    s.clickFired = false;
    if (!config.momentary) {
        out.push_back({index, Event::PRESS});
    } else if (config.clickOnPress[index] || !config.longPress[index]) {
        s.clickFired = true;
        out.push_back({index, Event::CLICK});
    }
}

void ButtonHandler::release(uint8_t index, std::vector<Pending> &out) {
    State &s = state[index];
    if (!s.logical)
        return;
    s.logical = false;
    if (!config.momentary) {
        out.push_back({index, Event::RELEASE});
    } else if (s.longFired) {
        out.push_back({index, Event::LONG_PRESS_END});
    } else if (s.clickFired) {
        out.push_back({index, Event::CLICK_END});
    } else {
        out.push_back({index, Event::CLICK});
    }
}

#ifdef GM_SWITCH_RESYNC
void ButtonHandler::onLinkUp(unsigned long now) {
    std::lock_guard<std::mutex> guard(mutex);
    resync.linkUp(now);
}

// True if the report is no edge (T-69, SwitchResync.h). A switch found on counts as pressed from then on, so that turning it
// off is an ordinary release: it ends what a release ends (Steam, a brew) and clears the "steam switch on" warning.
bool ButtonHandler::resyncReport(uint8_t index, bool pressed, unsigned long now) {
    {
        std::lock_guard<std::mutex> guard(mutex);
        switch (resync.classify(index, pressed, !config.momentary, now)) {
        case SwitchResync::Verdict::EDGE:
            return false;
        case SwitchResync::Verdict::IGNORE:
            return true;
        case SwitchResync::Verdict::FOUND_ON: {
            State &s = state[index];
            s.logical = true;
            // A combo held through the controller's restart: the controller's report starts this switch afresh, so its
            // release is its own again, and the combo ends once neither switch still belongs to it.
            if (s.consumed) {
                s.consumed = false;
                if (comboActive && !state[1 - index].consumed) {
                    comboActive = false;
                    state[COMBO_BUTTON].logical = false;
                }
            }
            break;
        }
        }
    }
    emit({{index, Event::FOUND_ON}});
    return true;
}
#endif

void ButtonHandler::emit(const std::vector<Pending> &events) {
    if (!callback)
        return;
    for (const auto &e : events)
        callback(e.index, e.event);
}
