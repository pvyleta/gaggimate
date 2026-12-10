#ifndef OTA_START_GATE_H
#define OTA_START_GATE_H

// Whether an update asked for over the web may start now. An update ends in a restart of the module, so it must not
// start while a shot, steam, hot water or grind runs (the process would be cut off half way, with the boiler still
// heating) or while the controller tunes its PID (the result would arrive at a module that no longer waits for it). One
// update at a time, too. When it may start, the caller puts the machine in Standby first (Controller::onOTAUpdate()), so
// a request that would install nothing is refused as well: it would only leave the machine cooling in Standby.
// Pure, no Arduino: test/fork/test_ota_start_gate.
namespace ota_start_gate {

enum class Refusal : unsigned char { None, Updating, ProcessActive, Autotuning, NothingOffered };

// Whether GitHubOTA::update(controller, display) would install anything: the parts asked for, against what the last
// update check offered (GitHubOTA::isUpdateAvailable(true) and (false)).
inline bool offered(bool controllerAsked, bool controllerOffered, bool displayAsked, bool displayOffered) {
    return (controllerAsked && controllerOffered) || (displayAsked && displayOffered);
}

// The first reason that holds, in this order, or None. What the machine is doing comes before the offer, so that the
// process gate shows even when nothing is offered.
inline Refusal refusal(bool otherUpdate, bool processActive, bool autotuning, bool updateOffered) {
    if (otherUpdate)
        return Refusal::Updating;
    if (processActive)
        return Refusal::ProcessActive;
    if (autotuning)
        return Refusal::Autotuning;
    if (!updateOffered)
        return Refusal::NothingOffered;
    return Refusal::None;
}

// The "reason" of the evt:ota-refused event, for a client to show as it is.
inline const char *reason(Refusal refusal) {
    switch (refusal) {
    case Refusal::Updating:
        return "another update is under way";
    case Refusal::ProcessActive:
        return "a shot, steam, hot water or grind is running";
    case Refusal::Autotuning:
        return "the PID autotune is running";
    case Refusal::NothingOffered:
        return "no update is offered";
    case Refusal::None:
        break;
    }
    return "";
}

} // namespace ota_start_gate

#endif // OTA_START_GATE_H
