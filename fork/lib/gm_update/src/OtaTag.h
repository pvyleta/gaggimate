#ifndef GM_OTA_TAG_H
#define GM_OTA_TAG_H

#include <string.h>

// Fork (pvyleta/gaggimate), used with GM_OTA_INSTALL_TAG. The fork publishes test builds, v<X>.<Y>.<Z>-g<7 hex digits>,
// as pre-releases, and releases under the names of releasing.md 3.1. A commit hash says nothing about age, so a test build
// cannot be ordered against another version: the module installs it only when it is asked for by name. Pure, no Arduino:
// test/fork/test_ota_install_tag.
namespace gm_ota {

constexpr size_t MAX_TAG_LENGTH = 32;

inline bool isDigit(char c) { return c >= '0' && c <= '9'; }
inline bool isLetterOrDigit(char c) { return isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// The part of a version after its first '-', for a test build: "g1a2b3c4".
inline bool isTestSuffix(const char *suffix) {
    if (suffix == nullptr || suffix[0] != 'g' || strlen(suffix) != 8)
        return false;
    for (int i = 1; i < 8; i++) {
        if (!isDigit(suffix[i]) && (suffix[i] < 'a' || suffix[i] > 'f'))
            return false;
    }
    return true;
}

// Whether a tag may be installed by name. Like upstream, the module puts no rule on how a release is named ("v1.10.0",
// "nightly", "v1.10.0-mateuino1" and any later word all pass); the only rule is that the tag is pasted into the download
// URL as one path segment of the fork's own repository. So only letters, digits, '.', '_' and '-' pass, starting with a
// letter or a digit: no slash, '?', '#', '%' or space can leave the segment, and "." or ".." cannot be one.
inline bool isInstallableTag(const char *tag) {
    if (tag == nullptr || !isLetterOrDigit(tag[0]))
        return false;
    size_t length = 0;
    for (const char *p = tag; *p != '\0'; p++, length++) {
        if (length >= MAX_TAG_LENGTH || !(isLetterOrDigit(*p) || *p == '.' || *p == '_' || *p == '-'))
            return false;
    }
    return true;
}

// Whether the web UI's Update offers the latest release. A running test build is always offered it, as the way back,
// unless the release found is itself shaped like a test build. Otherwise `newer`, upstream's version comparison, decides.
// latestSuffix is the found version's part after its first '-', null for a plain "v1.11.0"; this is asked only after a
// check found a version.
inline bool offered(const char *runningSuffix, const char *latestSuffix, bool newer) {
    if (isTestSuffix(runningSuffix))
        return !isTestSuffix(latestSuffix);
    return newer;
}

// An install by tag restarts the module, which then also replaces the controller's firmware, and nobody need be at the
// machine to see it: only in Standby with nothing going on.
inline bool installAllowed(bool standby, bool processActive, bool autotuning, bool updating) {
    return standby && !processActive && !autotuning && !updating;
}

} // namespace gm_ota

#endif // GM_OTA_TAG_H
