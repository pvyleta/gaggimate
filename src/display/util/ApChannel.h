#ifndef APCHANNEL_H
#define APCHANNEL_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>

// Picks the channel of the display's own access point: of the usual three that do not overlap, the one that receives the
// least from other networks, leaving out those with loud noise. A scan does not show that noise: another kind of radio near
// the owner's wide display kept its access point off the air on channels 1 to 3, which looked the emptiest because other
// networks were drowned there too (#595). Such a source can also pause while the display measures (#599). So a channel comes
// second when it was loud before, or when nobody is heard near it while others are heard elsewhere.
// Pure, no Arduino: test/fork/test_ap_channel.
class ApChannel {
  public:
    // The first wins a tie. Not 1, the library's default: every access point that never chose a channel is there.
    static constexpr uint8_t CANDIDATES[] = {6, 11, 1};
    static constexpr size_t COUNT = std::size(CANDIDATES);
    static constexpr size_t ROUNDS = 15; // of noise measurements over the candidates, about 5 s in all
    static constexpr int OVERLAP = 5;    // networks this many channels apart no longer disturb each other
    static constexpr int NEAR = 2;       // a network at most this many channels away shows that a channel can be used

    // In dBm. Measured near that radio: -72 to -78, and out of range (-126 and below) at its centre; elsewhere -92 to -96.
    static constexpr int LOUD = -85;
    static constexpr int OUT_OF_RANGE = -115;
    static constexpr int UNKNOWN = 0;

    static bool isLoud(int noise) { return noise != UNKNOWN && (noise > LOUD || noise <= OUT_OF_RANGE); }

    // Forgets the last search, except for which channels were loud: that stays until the restart.
    void startSearch() {
        for (size_t i = 0; i < COUNT; i++) {
            heard[i] = 0;
            someoneNear[i] = false;
            noise[i] = UNKNOWN;
        }
    }

    // A network that a scan heard.
    void add(int channel, int rssi) {
        for (size_t i = 0; i < COUNT; i++) {
            const int distance = std::abs(channel - static_cast<int>(CANDIDATES[i]));
            if (distance <= NEAR)
                someoneNear[i] = true;
            if (distance < OVERLAP)
                heard[i] += std::pow(10.0f, static_cast<float>(rssi) / 10.0f) * static_cast<float>(OVERLAP - distance) / OVERLAP;
        }
    }

    // The open access point's channel turned loud, which the measurements of the next search may miss.
    void markLoud(uint8_t channel) {
        for (size_t i = 0; i < COUNT; i++)
            wasLoud[i] = wasLoud[i] || CANDIDATES[i] == channel;
    }

    // The loudest measurement counts: the source may pause during the others.
    void addNoise(size_t candidate, int dbm) {
        wasLoud[candidate] = wasLoud[candidate] || isLoud(dbm);
        if (dbm != UNKNOWN && (noise[candidate] == UNKNOWN || loudness(dbm) > loudness(noise[candidate])))
            noise[candidate] = dbm;
    }

    size_t bestCandidate() const {
        size_t best = 0;
        for (size_t i = 1; i < COUNT; i++) {
            if (isBetter(i, best))
                best = i;
        }
        return best;
    }

    uint8_t best() const { return CANDIDATES[bestCandidate()]; }
    bool allLoud() const { return isLoud(noise[bestCandidate()]); }

  private:
    // 0 is best.
    int rank(size_t candidate) const {
        if (isLoud(noise[candidate]))
            return 2;
        const bool othersHeard = std::any_of(std::begin(someoneNear), std::end(someoneNear), [](bool near) { return near; });
        return wasLoud[candidate] || (othersHeard && !someoneNear[candidate]) ? 1 : 0;
    }

    bool isBetter(size_t a, size_t b) const {
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        if (isLoud(noise[a]))
            return loudness(noise[a]) < loudness(noise[b]);
        return heard[a] < heard[b];
    }

    static int loudness(int dbm) { return dbm <= OUT_OF_RANGE ? 0 : dbm; }

    float heard[COUNT] = {}; // mW, weighted by the overlap
    bool someoneNear[COUNT] = {};
    int noise[COUNT] = {}; // UNKNOWN until measured
    bool wasLoud[COUNT] = {};
};

// When the open access point's channel is measured again, and when it is given up. Only while nobody is connected: a move
// would cut them off, and somebody who is connected shows that the channel works.
class ApChannelWatch {
  public:
    static constexpr uint32_t INTERVAL_MS = 15000;
    static constexpr int LOUD_IN_A_ROW = 2;

    void start(uint32_t now) {
        since = now;
        loud = 0;
    }

    // inUse: a client is connected, or something runs that the radio must not disturb; the watch starts over after it.
    // joining: a try for the home Wi-Fi has the radio. It only delays the measurement.
    bool isDue(uint32_t now, bool inUse, bool joining) {
        if (inUse) {
            start(now);
            return false;
        }
        if (joining || now - since < INTERVAL_MS)
            return false;
        since = now;
        return true;
    }

    // Takes a measurement; true when it is time to look for another channel.
    bool measured(int noise) {
        loud = ApChannel::isLoud(noise) ? loud + 1 : 0;
        if (loud < LOUD_IN_A_ROW)
            return false;
        loud = 0;
        return true;
    }

  private:
    uint32_t since = 0;
    int loud = 0;
};

#endif // APCHANNEL_H
