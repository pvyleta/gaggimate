#pragma once

#include <atomic>
#include <cstdint>
#include <cstdlib>

// Which touches the wide display's driver believes. No Arduino or LVGL in here, so that the host tests can include it.

// Ends the following of a finger that never lifts, such as water on the glass. The UI task waits while a finger is
// followed, so without an end the screen would freeze, the Stop button with it.
class FollowLimit {
  public:
    static constexpr int STILL_PX = 3;
    static constexpr uint32_t STILL_MS = 2000;
    static constexpr uint32_t LONGEST_MS = 5000; // water can also creep

    FollowLimit(int x, int y, uint32_t now) : FollowLimit(x, y, now, now) {}
    // since: when the UI task began to wait, which can be a few swipes earlier
    FollowLimit(int x, int y, uint32_t now, uint32_t since) : x(x), y(y), start(since), movedAt(now) {}

    bool over(int atX, int atY, uint32_t now) {
        if (std::abs(atX - x) > STILL_PX || std::abs(atY - y) > STILL_PX) {
            x = atX;
            y = atY;
            movedAt = now;
        }
        return now - movedAt >= STILL_MS || now - start >= LONGEST_MS;
    }

  private:
    int x;
    int y;
    uint32_t start;
    uint32_t movedAt;
};

// Decides when a finger is gone. The chip can miss a few reads in a row, so the misses themselves must last. Counted from
// the last read that found the finger, the 20 ms a picture takes to go out would use up that time, and two misses 3 ms
// apart would end a swipe under a moving finger. One task reports the reads, another may ask.
class TouchRelease {
  public:
    static constexpr int GONE_READS = 2;
    static constexpr uint32_t GONE_MS = 10; // longer, and a row let go stands still before it settles

    void seen() { misses = 0; }
    void missed(uint32_t now) {
        if (misses == 0)
            missedAt = now;
        ++misses;
    }
    bool lifted(uint32_t now) const { return misses >= GONE_READS && now - missedAt >= GONE_MS; }

  private:
    std::atomic<int> misses{0}; // in a row
    std::atomic<uint32_t> missedAt{0};
};

// Decides whether a touch the UI does not know about yet may reach it.
class TouchGuard {
  public:
    static constexpr int STALE_PX = 12;      // a new touch this near the end of the last one may be the chip's old point
    static constexpr uint32_t STALE_MS = 25; // for this long
    static constexpr int ELSEWHERE_PX = 60;  // the chip reports one touch, so this far from a stuck one is a finger
    static constexpr int RESTS_PX = 8;       // if it stays there
    static constexpr uint32_t GONE_MS = 20;  // the chip can miss a few reads in a row
    static constexpr int GONE_READS = 2;

    // The touch at this point never ended: it is no finger until it lifts.
    void ignoreUntilLifted(int x, int y, uint32_t now) {
        stuck = true;
        elsewhere = false;
        stuckX = x;
        stuckY = y;
        seenAt = now;
        missed = 0;
        heldAt = 0;
    }

    bool holding() const { return heldAt != 0; }

    // Call with every read while the UI knows of no touch. lastX and lastY are where the last touch ended.
    bool passes(bool touched, int x, int y, int lastX, int lastY, uint32_t now) {
        if (stuck)
            return leavesStuck(touched, x, y, now);
        if (!touched) {
            heldAt = 0; // over before it was passed on: dropped
            return false;
        }
        // One read is no touch yet: a splash or a bad read must not press Start.
        if (heldAt == 0) {
            heldAt = now == 0 ? 1 : now;
            return false;
        }
        // The chip may report a new touch where the last one ended, before it has measured where the finger is. LVGL gives
        // a tap to what lies under its first point, so such a point waits until the finger shows elsewhere or stays there.
        if (near(x, y, lastX, lastY, STALE_PX) && now - heldAt < STALE_MS)
            return false;
        heldAt = 0;
        return true;
    }

  private:
    static bool near(int x, int y, int toX, int toY, int px) { return std::abs(x - toX) <= px && std::abs(y - toY) <= px; }

    // A finger put down while the stuck touch is still there must work, or Stop would not.
    bool leavesStuck(bool touched, int x, int y, uint32_t now) {
        if (!touched) {
            if (++missed >= GONE_READS && now - seenAt >= GONE_MS)
                stuck = false;
            return false;
        }
        seenAt = now;
        missed = 0;
        if (elsewhere && near(x, y, stuckX, stuckY, RESTS_PX)) {
            stuck = false;
            return true;
        }
        elsewhere = !near(x, y, stuckX, stuckY, ELSEWHERE_PX);
        stuckX = x;
        stuckY = y;
        return false;
    }

    bool stuck = false;
    bool elsewhere = false; // the last read was far from the one before
    int stuckX = 0;
    int stuckY = 0;
    uint32_t seenAt = 0;
    int missed = 0;
    uint32_t heldAt = 0; // when a touch landed that is not passed on yet, else 0
};
