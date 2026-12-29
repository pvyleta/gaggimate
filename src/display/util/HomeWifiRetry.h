#ifndef HOMEWIFIRETRY_H
#define HOMEWIFIRETRY_H

#include <cstdint>

// When the display tries the home Wi-Fi again while its own access point is open. A try makes the radio visit every
// channel, which a client of the access point notices as a short pause, so tries are rarer while one is connected.
// Pure, no Arduino: test/fork/test_home_wifi_retry.
class HomeWifiRetry {
  public:
    enum class Action { None, Begin, GiveUp };

    static constexpr uint32_t FIRST_MS = 15000;            // after the access point opened, whoever is connected to it
    static constexpr uint32_t INTERVAL_MS = 60000;         // from the end of one try to the next
    static constexpr uint32_t CLIENT_INTERVAL_MS = 300000; // the same while a client is on the access point
    static constexpr uint32_t TRY_MS = 15000;              // how long one try may take

    void start(uint32_t now) {
        enabled = true;
        trying = false;
        first = true;
        since = now;
    }

    void stop() { enabled = trying = false; }

    bool isTrying() const { return trying; }

    // The station reported that it could not join.
    void failed(uint32_t now) {
        if (trying)
            endTry(now);
    }

    // busy: something runs that the radio must not disturb. It delays a try and does not end one.
    Action update(uint32_t now, bool clientConnected, bool busy) {
        if (!enabled)
            return Action::None;
        if (trying) {
            if (now - since < TRY_MS)
                return Action::None;
            endTry(now);
            return Action::GiveUp;
        }
        const uint32_t wait = first ? FIRST_MS : clientConnected ? CLIENT_INTERVAL_MS : INTERVAL_MS;
        if (busy || now - since < wait)
            return Action::None;
        trying = true;
        since = now;
        return Action::Begin;
    }

  private:
    void endTry(uint32_t now) {
        trying = false;
        first = false;
        since = now;
    }

    bool enabled = false;
    bool trying = false;
    bool first = true;
    uint32_t since = 0; // the access point's opening, a try's start or its end
};

// When the display stops waiting for a home Wi-Fi it was on and opens its own access point, so that it stays reachable.
class HomeWifiLoss {
  public:
    static constexpr uint32_t WAIT_MS = 60000; // longer than most routers' channel change, shorter than their restart

    // Call it steadily after a join. busy: something runs that the radio must not disturb. It delays the end only.
    bool isLost(uint32_t now, bool connected, bool busy) {
        if (connected || !counting) {
            counting = !connected;
            since = now;
            return false;
        }
        if (busy || now - since < WAIT_MS)
            return false;
        counting = false;
        return true;
    }

  private:
    bool counting = false;
    uint32_t since = 0; // when the connection was first seen gone
};

#endif // HOMEWIFIRETRY_H
