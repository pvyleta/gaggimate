#ifndef OTASTARTGATE_H
#define OTASTARTGATE_H

#include <cstdint>

// Whether an update requested over the web may start. An update ends in a restart, so it must not cut off a running
// process or a PID autotune. The caller puts the machine in Standby before the download, so a request that would install
// nothing is refused as well: it would only leave the machine cooling down.
enum class OtaRefusal : uint8_t { None, Updating, ProcessActive, Autotuning, NothingOffered };

// The machine's state comes before the offer, so that a client learns about a running process even when nothing is
// offered.
inline OtaRefusal otaStartRefusal(bool updating, bool processActive, bool autotuning, bool updateOffered) {
    if (updating)
        return OtaRefusal::Updating;
    if (processActive)
        return OtaRefusal::ProcessActive;
    if (autotuning)
        return OtaRefusal::Autotuning;
    if (!updateOffered)
        return OtaRefusal::NothingOffered;
    return OtaRefusal::None;
}

// The `reason` of evt:ota-refused. The web UI maps these to its own texts.
inline const char *otaRefusalReason(OtaRefusal refusal) {
    switch (refusal) {
    case OtaRefusal::Updating:
        return "updating";
    case OtaRefusal::ProcessActive:
        return "process";
    case OtaRefusal::Autotuning:
        return "autotune";
    case OtaRefusal::NothingOffered:
        return "nothing";
    case OtaRefusal::None:
        break;
    }
    return "";
}

#endif // OTASTARTGATE_H
