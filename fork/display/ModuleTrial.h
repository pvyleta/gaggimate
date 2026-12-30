#ifndef MODULE_TRIAL_H
#define MODULE_TRIAL_H

// The check that decides whether the module keeps a new image of its own (GM_MODULE_ROLLBACK, ModuleRollback.cpp).
// ESP-IDF's bootloader starts an image that an update wrote on trial ("pending verify"); if the module restarts before
// the image is marked valid, the bootloader boots the previous image instead. Arduino marks every image valid at start
// unless verifyRollbackLater() returns true, and ModuleRollback makes it do so and runs this check in its place.
// Pure, no Arduino: test/fork/test_module_trial.
//
// - Healthy means what the next update needs, so that a kept image can always be replaced over Wi-Fi: on the network the
//   module is set up for (the home Wi-Fi when its credentials are saved, which is where the download comes from, and
//   otherwise its own access point), its web server started and its main loop running.
// - J1 is left out. The BlackPill has its own trial and revert for its builds, it may be unpowered (off mains with the
//   module on its USB, L-179), and the controller update at start can still be running when the check decides.
// - Kept once healthy after MIN_UPTIME_MS of running, so that an image that crashes in its first minute goes back.
// - Rolled back if not healthy by DEADLINE_MS. An update that runs then (the controller update over J1) finishes first, for
//   up to UPDATE_GRACE_MS more, so that the module's restart does not cut its transfer.
// - Any restart before the image is kept brings the previous image back: a crash or a watchdog, as intended, and also a
//   power-off or a restart asked for in the web UI. The network watchdog's restart cannot come that early (it needs 15
//   minutes of uptime). MIN_UPTIME_MS is kept short for these.

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace gm {

// The values of ESP-IDF's esp_ota_img_states_t (esp_flash_partitions.h). ModuleRollback.cpp checks them with static_asserts.
enum ModuleImageState : uint32_t {
    MODULE_IMAGE_NEW = 0x0U,
    MODULE_IMAGE_PENDING_VERIFY = 0x1U,
    MODULE_IMAGE_VALID = 0x2U,
    MODULE_IMAGE_INVALID = 0x3U,
    MODULE_IMAGE_ABORTED = 0x4U,
    MODULE_IMAGE_UNDEFINED = 0xFFFFFFFFU,
};

namespace trial {

constexpr uint32_t MIN_UPTIME_MS = 60000;
constexpr uint32_t DEADLINE_MS = 180000;
constexpr uint32_t UPDATE_GRACE_MS = 120000;
constexpr uint32_t LOOP_STALL_MS = 5000; // the Arduino loop counts as running if it ran this recently
// The deadline comes well after what a good start takes: the home Wi-Fi (10 s, WIFI_CONNECT_TIMEOUT_MS, and the first
// tries after a missed join, HomeWifiRetry) and the controller check that holds the startup mode (at most 60 s,
// StartupModeHold::LIMIT_MS).
static_assert(LOOP_STALL_MS < MIN_UPTIME_MS && MIN_UPTIME_MS < DEADLINE_MS, "the limits keep their order");

// What the module does at start with the image it runs.
enum class Start : uint8_t {
    NotOnTrial, // kept already (valid), or written over USB (undefined): nothing to check
    OnTrial,    // pending verify: run the check
    NoFallback, // pending verify, but no other image could be booted instead: keep it at once
    NoRollback, // new: the bootloader did not move it to pending verify, so it cannot roll it back either
    Unknown,    // the state could not be read, or has a value this code does not know: leave it alone
};

// `state` is the running image's esp_ota_img_states_t, if `stateRead`. `rollbackPossible` is
// esp_ota_check_rollback_is_possible(): another slot holds an image the bootloader would boot.
inline Start classifyStart(bool stateRead, uint32_t state, bool rollbackPossible) {
    if (!stateRead)
        return Start::Unknown;
    switch (state) {
    case MODULE_IMAGE_PENDING_VERIFY:
        return rollbackPossible ? Start::OnTrial : Start::NoFallback;
    case MODULE_IMAGE_NEW:
        return Start::NoRollback;
    case MODULE_IMAGE_VALID:
    case MODULE_IMAGE_UNDEFINED:
        return Start::NotOnTrial;
    default: // invalid or aborted: the bootloader does not boot those, so this cannot be the running image
        return Start::Unknown;
    }
}

// One look at the module, taken about once a second while the image runs on trial.
struct Health {
    bool benchBuild = false;     // built never to pass (GM_MODULE_TRIAL_NEVER_HEALTHY), to test the rollback on the bench
    bool homeWifiSet = false;    // credentials for the home Wi-Fi are saved
    bool homeWifiJoined = false; // the station is connected
    bool accessPoint = false;    // the module's own access point is up
    bool webServer = false;      // the web server has started
    bool loopRunning = false;    // the Arduino loop ran within LOOP_STALL_MS
    bool updateRunning = false;  // between ota:update:start and ota:update:end
};

// The first thing that keeps the module from being healthy, in this order. The values are kept in the preferences.
enum class Fault : uint8_t {
    None = 0,
    BenchBuild = 1,
    NoHomeWifi = 2,
    NoAccessPoint = 3,
    NoWebServer = 4,
    LoopStalled = 5,
};

inline Fault firstFault(const Health &h) {
    if (h.benchBuild)
        return Fault::BenchBuild;
    if (h.homeWifiSet && !h.homeWifiJoined)
        return Fault::NoHomeWifi;
    if (!h.homeWifiSet && !h.accessPoint)
        return Fault::NoAccessPoint;
    if (!h.webServer)
        return Fault::NoWebServer;
    if (!h.loopRunning)
        return Fault::LoopStalled;
    return Fault::None;
}

inline const char *faultText(Fault fault) {
    switch (fault) {
    case Fault::None:
        return "healthy";
    case Fault::BenchBuild:
        return "a bench build that never passes";
    case Fault::NoHomeWifi:
        return "not on the home Wi-Fi";
    case Fault::NoAccessPoint:
        return "no access point";
    case Fault::NoWebServer:
        return "the web server has not started";
    case Fault::LoopStalled:
        return "the main loop has stalled";
    }
    return "unknown";
}

enum class Verdict : uint8_t {
    Wait,
    Keep,     // esp_ota_mark_app_valid_cancel_rollback()
    RollBack, // esp_ota_mark_app_invalid_rollback_and_reboot()
};

struct Decision {
    Verdict verdict;
    Fault fault; // why it is not kept yet, or why it goes back; None once it is kept
};

// `uptimeMs` counts from the module's start, which is when the trial starts.
inline Decision decide(uint32_t uptimeMs, const Health &h) {
    const Fault fault = firstFault(h);
    if (fault == Fault::None)
        return {uptimeMs >= MIN_UPTIME_MS ? Verdict::Keep : Verdict::Wait, Fault::None};
    if (uptimeMs < DEADLINE_MS || (h.updateRunning && uptimeMs - DEADLINE_MS < UPDATE_GRACE_MS))
        return {Verdict::Wait, fault};
    return {Verdict::RollBack, fault};
}

// How the last trial ended, as the module keeps it in the preferences, so that the image that runs after a rollback can
// say why the other one went back. The values are kept in the preferences.
enum class Outcome : uint8_t {
    OnTrial = 0, // no verdict: the module restarted during the trial, and the bootloader rolled the image back
    Kept = 1,
    RolledBack = 2, // the check failed; the fault says why
};

// Is the other slot's image one that was rolled back? Its esp_ota_img_states_t.
inline bool rolledBack(uint32_t state) { return state == MODULE_IMAGE_INVALID || state == MODULE_IMAGE_ABORTED; }

// The line the module logs at start when the other slot holds an image that was rolled back. `recordMatches` says that
// the kept record of the last trial is that image's (the same ELF SHA-256); then `version`, `outcome` and `fault` are the
// record's. Returns the length written, or a negative value if nothing fits.
inline int formatRolledBack(char *out, size_t cap, const char *slot, bool recordMatches, const char *version, Outcome outcome,
                            Fault fault) {
    if (out == nullptr || cap == 0)
        return -1;
    int used;
    if (recordMatches && outcome == Outcome::RolledBack) {
        used = snprintf(out, cap, "slot %s holds %s, rolled back: its check failed (%s)", slot, version, faultText(fault));
    } else if (recordMatches && outcome == Outcome::OnTrial) {
        used = snprintf(out, cap,
                        "slot %s holds %s, rolled back: restarted during its trial (crash, watchdog, power cut or restart)", slot,
                        version);
    } else {
        // No record of this image's trial: one written before this check existed, or a record overwritten since. A kept
        // record cannot describe a rolled-back image either.
        used = snprintf(out, cap, "slot %s holds an image that was rolled back; no record of its trial", slot);
    }
    if (used < 0 || static_cast<size_t>(used) >= cap)
        return -1;
    return used;
}

// The first `bytes` bytes of an ELF SHA-256 as lowercase hex, as esp_ota_get_app_elf_sha256() writes it. `out` needs
// 2 * bytes + 1 chars. Returns false if it does not fit.
inline bool elfShaPrefix(char *out, size_t cap, const uint8_t *sha, size_t bytes) {
    if (out == nullptr || sha == nullptr || cap < 2 * bytes + 1)
        return false;
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < bytes; ++i) {
        out[2 * i] = digits[sha[i] >> 4];
        out[2 * i + 1] = digits[sha[i] & 0x0F];
    }
    out[2 * bytes] = '\0';
    return true;
}

} // namespace trial
} // namespace gm

#endif // MODULE_TRIAL_H
