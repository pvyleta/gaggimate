#ifndef HOMEWIFIRETRY_H
#define HOMEWIFIRETRY_H

#include <cstdint>

// When the display tries the home Wi-Fi again while its own access point is open. A try makes the radio visit every
// channel, which a client of the access point notices as a short pause, so tries are rarer while one is connected. A join
// alone proves little: on a disturbed channel the display joins and then hears no answers. So the access point stays open
// until the router has answered most of a few questions (HomeWifiAnswer.h).
// Pure, no Arduino: test/fork/test_home_wifi_retry.
class HomeWifiRetry {
  public:
    enum class Action { None, Begin, Ask, Accept, GiveUp };

    static constexpr uint32_t FIRST_MS = 15000;              // after the access point opened, whoever is connected to it
    static constexpr uint32_t INTERVAL_MS = 60000;           // from the end of one try to the next
    static constexpr uint32_t CLIENT_INTERVAL_MS = 300000;   // the same while a client is on the access point
    static constexpr uint32_t UNUSABLE_INTERVAL_MS = 300000; // the same after a join without enough answers
    static constexpr uint32_t TRY_MS = 15000;                // how long one try may take to join
    static constexpr uint32_t ASK_MS = 1000;                 // from one question to the next after the join
    static constexpr int ASKS = 10;
    static constexpr int MIN_ANSWERS = 8;

    // unusable: the access point opened because the home Wi-Fi was joined and did not answer.
    void start(uint32_t now, bool unusable = false) {
        enabled = true;
        trying = checking = false;
        wait = unusable ? UNUSABLE_INTERVAL_MS : FIRST_MS;
        since = now;
    }

    void stop() { enabled = trying = checking = false; }

    // From the start of a join to the last answer.
    bool isTrying() const { return trying; }

    // The station joined. From here on update() asks for questions to the router.
    void joined(uint32_t now) {
        if (!enabled || checking)
            return;
        trying = checking = true;
        asked = answers = 0;
        waiting = false;
        since = now - ASK_MS; // the first question at once
    }

    // The station could not join, or lost the network again.
    void failed(uint32_t now) {
        if (trying)
            endTry(now);
    }

    // answered: the router answered the question before. busy: something runs that the radio must not disturb. It delays a
    // try or the questions, and does not end them.
    Action update(uint32_t now, bool clientConnected, bool busy, bool answered) {
        if (!enabled)
            return Action::None;
        if (checking)
            return check(now, busy, answered);
        if (trying) {
            if (now - since < TRY_MS)
                return Action::None;
            endTry(now);
            return Action::GiveUp;
        }
        const uint32_t interval = clientConnected && wait == INTERVAL_MS ? CLIENT_INTERVAL_MS : wait;
        if (busy || now - since < interval)
            return Action::None;
        trying = true;
        since = now;
        return Action::Begin;
    }

  private:
    Action check(uint32_t now, bool busy, bool answered) {
        if (busy) { // the question before it is not counted
            if (waiting)
                asked--;
            waiting = false;
            since = now;
            return Action::None;
        }
        if (now - since < ASK_MS)
            return Action::None;
        since = now;
        if (waiting && answered)
            answers++;
        if (answers >= MIN_ANSWERS) {
            stop();
            return Action::Accept;
        }
        if (asked - answers > ASKS - MIN_ANSWERS) {
            endTry(now);
            return Action::GiveUp;
        }
        asked++;
        waiting = true;
        return Action::Ask;
    }

    void endTry(uint32_t now) {
        wait = checking ? UNUSABLE_INTERVAL_MS : INTERVAL_MS;
        trying = checking = false;
        since = now;
    }

    bool enabled = false;
    bool trying = false;
    bool checking = false; // joined, and asking the router
    int asked = 0;
    int answers = 0;
    bool waiting = false; // for the answer to a question
    uint32_t wait = FIRST_MS;
    uint32_t since = 0; // the access point's opening, a try's start or its end, or the last question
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

// When a home Wi-Fi that the display does join is of no use: the router leaves most questions unanswered for minutes. It
// also covers joins that keep breaking off, each of which starts HomeWifiLoss anew.
class HomeWifiUse {
  public:
    static constexpr uint32_t ASK_MS = 5000;
    static constexpr int WINDOW = 36;     // the last 3 minutes
    static constexpr int MIN_ANSWERS = 9; // of them; a working network, however busy, answers nearly all

    void start(uint32_t now) {
        history = 0;
        asked = 0;
        waiting = false;
        since = now;
    }

    // True when it is time for the next question to the router. busy: something runs that would delay the answers; the
    // question before it is not counted.
    bool shouldAsk(uint32_t now, bool answered, bool busy) {
        if (busy) {
            waiting = false;
            since = now;
            return false;
        }
        if (now - since < ASK_MS)
            return false;
        since = now;
        if (waiting) {
            history = (history << 1 | (answered ? 1 : 0)) & ((uint64_t{1} << WINDOW) - 1);
            if (asked < WINDOW)
                asked++;
        }
        waiting = true;
        return true;
    }

    bool isUnusable() const {
        int answers = 0;
        for (uint64_t rest = history; rest != 0; rest &= rest - 1)
            answers++;
        return asked == WINDOW && answers < MIN_ANSWERS;
    }

  private:
    uint64_t history = 0; // one bit per question, the latest lowest
    int asked = 0;
    bool waiting = false; // for the answer to a question
    uint32_t since = 0;
};

#endif // HOMEWIFIRETRY_H
