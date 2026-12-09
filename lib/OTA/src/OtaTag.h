#ifndef GM_OTA_TAG_H
#define GM_OTA_TAG_H

#include <string.h>

// Fork (pvyleta/gaggimate), used with GM_OTA_INSTALL_TAG. The fork publishes two kinds of release (fork/docs/RELEASES.md 2):
//   v<X>.<Y>.<Z>-g<7 hex digits>   a test build of one commit, published as a pre-release
//   v<X>.<Y>.<Z>-gaggifree<N>      a release
// A commit hash says nothing about age, so a test build cannot be ordered against another version: the module installs it
// only when it is asked for by name. Pure, no Arduino: test/fork/test_ota_install_tag.
namespace gm_ota {

inline bool isDigit(char c) { return c >= '0' && c <= '9'; }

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

// The same for a release: "gaggifree7".
inline bool isReleaseSuffix(const char *suffix) {
    static const char PREFIX[] = "gaggifree";
    const size_t prefixLength = strlen(PREFIX);
    if (suffix == nullptr || strncmp(suffix, PREFIX, prefixLength) != 0)
        return false;
    const char *number = suffix + prefixLength;
    if (*number < '1' || *number > '9')
        return false;
    while (isDigit(*number))
        number++;
    return *number == '\0';
}

// A whole tag. It becomes part of the download URL, so nothing but the two shapes above may pass: a slash or a further dot
// could point the download at another repository.
inline bool isInstallableTag(const char *tag) {
    if (tag == nullptr || tag[0] != 'v' || strlen(tag) > 32)
        return false;
    const char *p = tag + 1;
    for (int part = 0; part < 3; part++) {
        if (!isDigit(*p))
            return false;
        while (isDigit(*p))
            p++;
        if (*p != (part < 2 ? '.' : '-'))
            return false;
        p++;
    }
    return isTestSuffix(p) || isReleaseSuffix(p);
}

// Whether the web UI's Update offers the latest release. A running test build is always offered it, as the way back.
// Otherwise `newer`, upstream's version comparison, decides. latestSuffix is null when no check has found a release.
inline bool offered(const char *runningSuffix, const char *latestSuffix, bool newer) {
    if (isTestSuffix(runningSuffix))
        return isReleaseSuffix(latestSuffix);
    return newer;
}

// An install by tag restarts the module, which then also replaces the controller's firmware, and nobody need be at the
// machine to see it: only in Standby with nothing going on.
inline bool installAllowed(bool standby, bool processActive, bool autotuning, bool updating) {
    return standby && !processActive && !autotuning && !updating;
}

} // namespace gm_ota

#endif // GM_OTA_TAG_H
