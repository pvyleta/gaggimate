#ifndef SHOT_LOG_READER_H
#define SHOT_LOG_READER_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <ShotTrace.h>
#include <display/models/shot_log_format.h>

// Reads what the wide display's shot history shows (#385) from the files the shot history plugin writes: the newest
// shots from /h/index.bin, and one shot's samples from its .slog. Pure: the caller reads the bytes.
namespace shot_log {

struct Shot {
    uint32_t id;
    uint32_t timestamp; // epoch seconds, 0 when the clock was not set
    uint32_t durationMs;
    float weight;
    float maxPressure;
    std::string profile;
};

inline bool readIndexHeader(const uint8_t *data, size_t size, ShotIndexHeader &out) {
    if (size < sizeof(ShotIndexHeader))
        return false;
    std::memcpy(&out, data, sizeof(out));
    return out.magic == SHOT_INDEX_MAGIC && out.entrySize == SHOT_INDEX_ENTRY_SIZE;
}

// The finished, kept shots among index entries, newest first. `entries` holds whole entries, oldest first, as the
// index's tail does.
inline std::vector<Shot> shotsFromEntries(const uint8_t *entries, size_t count, size_t max) {
    std::vector<Shot> out;
    for (size_t i = count; i-- > 0 && out.size() < max;) {
        ShotIndexEntry e;
        std::memcpy(&e, entries + i * SHOT_INDEX_ENTRY_SIZE, sizeof(e));
        if ((e.flags & SHOT_FLAG_DELETED) || !(e.flags & SHOT_FLAG_COMPLETED))
            continue;
        char name[sizeof(e.profileName) + 1] = {};
        std::memcpy(name, e.profileName, sizeof(e.profileName));
        out.push_back({e.id, e.timestamp, e.duration, e.volume / 10.0f, e.maxPressure / 10.0f, name});
    }
    return out;
}

// A shot's samples into a trace, which thins them as the live shot's are. False for a file this build cannot read.
inline bool readTrace(const uint8_t *data, size_t size, shot_trace::Trace &trace) {
    if (size < 8)
        return false;
    ShotLogHeader h{};
    std::memcpy(&h, data, std::min(size, sizeof(h)));
    if (h.magic != SHOT_LOG_MAGIC || h.version < 7 || size < h.headerSize)
        return false;
    const uint8_t sampleSize = shotLogSampleSize(h);
    if (sampleSize != SHOT_LOG_SAMPLE_SIZE)
        return false;
    trace.start();
    // Version 7 files mark a connected Bluetooth scale with an older bit, as the web app's parser reads them.
    const uint16_t scaleBit = h.version >= 8 ? SYSTEM_INFO_ACTIVE_SCALE_CONNECTED : SYSTEM_INFO_BLUETOOTH_SCALE_CONNECTED;
    for (size_t off = h.headerSize; off + sampleSize <= size; off += sampleSize) {
        ShotLogSample s;
        std::memcpy(&s, data + off, sizeof(s));
        const bool scale = (s.si & scaleBit) != 0;
        trace.add({s.t, s.cp / 10.0f, s.pf / 100.0f, (scale ? s.v : s.ev) / 10.0f, s.ct / 10.0f});
    }
    return true;
}

// "12 min ago", "3 h ago", "yesterday", "5 d ago"; empty when either clock is unknown.
inline std::string ago(uint32_t then, uint32_t now) {
    if (then == 0 || now < then || now < 1700000000u)
        return {};
    const uint32_t s = now - then;
    char buf[24];
    if (s < 60)
        return "just now";
    if (s < 3600)
        std::snprintf(buf, sizeof(buf), "%lu min ago", static_cast<unsigned long>(s / 60));
    else if (s < 86400)
        std::snprintf(buf, sizeof(buf), "%lu h ago", static_cast<unsigned long>(s / 3600));
    else if (s < 2 * 86400)
        return "yesterday";
    else
        std::snprintf(buf, sizeof(buf), "%lu d ago", static_cast<unsigned long>(s / 86400));
    return buf;
}

} // namespace shot_log

#endif // SHOT_LOG_READER_H
