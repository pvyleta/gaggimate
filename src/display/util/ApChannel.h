#ifndef APCHANNEL_H
#define APCHANNEL_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>

// Picks the channel of the display's own access point from a scan: the one that receives the least from other networks.
// Channel 1 is not a candidate, although it is the library's default and overlaps with neither of these two: on the wide
// display with the controller wired to it, the access point was never on the air on 1 and 3, and always on 6, 8, 9 and 11.
// A scan does not show that: 1 and 3 looked the emptiest. Pure, no Arduino: test/fork/test_ap_channel.
class ApChannel {
  public:
    static constexpr uint8_t CANDIDATES[] = {6, 11};
    static constexpr int OVERLAP = 5; // networks this many channels apart no longer disturb each other

    void add(int channel, int rssi) {
        for (size_t i = 0; i < std::size(CANDIDATES); i++) {
            const int distance = std::abs(channel - static_cast<int>(CANDIDATES[i]));
            if (distance < OVERLAP)
                heard[i] += std::pow(10.0f, static_cast<float>(rssi) / 10.0f) * static_cast<float>(OVERLAP - distance) / OVERLAP;
        }
    }

    uint8_t best() const { return CANDIDATES[std::min_element(std::begin(heard), std::end(heard)) - std::begin(heard)]; }

  private:
    float heard[std::size(CANDIDATES)] = {}; // mW, weighted by the overlap
};

#endif // APCHANNEL_H
