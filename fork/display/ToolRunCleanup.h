#ifndef TOOL_RUN_CLEANUP_H
#define TOOL_RUN_CLEANUP_H

#include <cstdint>
#include <string>

// When to put the machine back after a pump tool of the web UI (the pump calibrations, Tube fill) whose
// page is gone (#513). A tool saves and selects a profile of its own, runs it, and then its page selects Standby and the
// previous profile and deletes its own. If the page closes during the run, the machine stays in Brew on that profile, with
// a target of 1 to 30 C.
// Pure, no Arduino: test/fork/test_tool_run_cleanup. ToolRunCleanupPlugin does the work.
namespace tool_run {

// The same ids as TOOL_PROFILE_IDS in web/src/utils/toolProfile.js; web/test/tool-profile.test.js compares the two.
constexpr const char *PROFILE_IDS[] = {
    "pump-flow-calibration",
    "pump-flow-calibration-setup",
    "pump-flow-calibration-run",
    "tube-fill",
    // Up to v1.10.0 the web UI ran the cooling below 50 C on this one: an update may find it still selected.
    "boiler-cooling",
};

inline bool isToolProfile(const std::string &id) {
    for (const char *tool : PROFILE_IDS)
        if (id == tool)
            return true;
    return false;
}

// What a tool's run does, for a display that shows it.
enum class Tool : uint8_t { None, Calibration, TubeFill };

inline Tool toolOf(const std::string &id) {
    if (!isToolProfile(id))
        return Tool::None;
    if (id == "tube-fill")
        return Tool::TubeFill;
    if (id == "boiler-cooling")
        return Tool::None; // no tool runs it any more
    return Tool::Calibration;
}

class Cleanup {
  public:
    // A page that is still there needs up to 35 s after a run, to wait for the shot's log and fetch it, and a few seconds
    // between selecting its profile and the start.
    static constexpr uint32_t WAIT_MS = 60000;

    // The selected profile, at the start and at every selection, the same one again included.
    void selected(const std::string &id, uint32_t now) {
        if (!isToolProfile(id))
            _previous = id;
        _selected = id;
        _idleSince = now;
    }

    // Polled. `idle`: nothing runs and the machine could start a shot. True once a tool's profile has been selected on an
    // idle machine for WAIT_MS, and again after another WAIT_MS if it is still selected then.
    bool due(bool idle, uint32_t now) {
        if (!idle || !isToolProfile(_selected)) {
            _idleSince = now;
            return false;
        }
        if (now - _idleSince < WAIT_MS)
            return false;
        _idleSince = now;
        return true;
    }

    const std::string &toolProfile() const { return _selected; }
    // The last profile selected before the tool's; empty when the module restarted since.
    const std::string &previous() const { return _previous; }

  private:
    std::string _selected;
    std::string _previous;
    uint32_t _idleSince = 0;
};

} // namespace tool_run

#endif // TOOL_RUN_CLEANUP_H
