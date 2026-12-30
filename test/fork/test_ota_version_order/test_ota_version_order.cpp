// How the module orders the fork's version stamps when it looks for an update.
//
// The module offers an update when the published version is above its own stamp (update_required() in
// lib/OTA/src/common.cpp). Both sides are parsed with from_string() after the leading 'v' is cut (GitHubOTA.cpp), and
// compared with semver_compare() from the module's own semver.c. This suite runs those two files unchanged, so it shows
// what the module will do with the stamps that scripts/auto_firmware_version.py writes and that
// fork/scripts/release/release_fork.sh publishes (releasing.md section 3):
//
//   v1.10.0-mateuino1                 a release (the tag itself)
//   v1.10.0-mateuino1-12-g86e934a     a build 12 commits after that tag, as a build of master carries it
//   v1.10.0-mateuino1-12-g86e934a-dirty
//   v0.0.0-g8edc163                    an untagged build (L-166)
//   v1.10.0-87-g20fc70d                a build after upstream's tag, in a clone that has upstream's tags
//   v1.10.0-g1a2b3c4                   a test build, published as a pre-release and installed by its tag only
#include <unity.h>

#include <cstdio>
#include <string>
#include <vector>

// The little of Arduino's String that render_to_string() uses.
class String {
  public:
    String(const char *text = "") : _text(text) {}
    String(int value) : _text(std::to_string(value)) {}
    String operator+(const String &other) const { return String((_text + other._text).c_str()); }
    String &operator+=(const String &other) {
        _text += other._text;
        return *this;
    }
    friend String operator+(const char *left, const String &right) { return String(left) + right; }
    const char *c_str() const { return _text.c_str(); }

  private:
    std::string _text;
};

#include <semver_extensions.cpp>

void setUp() {}
void tearDown() {}

namespace {

// -1, 0 or 1, as the module compares two stamps. Each stamp starts with 'v', which the module cuts before parsing.
int compare(const char *left, const char *right) {
    semver_t a = from_string(std::string(left).substr(1));
    semver_t b = from_string(std::string(right).substr(1));
    const int result = semver_compare(a, b);
    semver_free(&a);
    semver_free(&b);
    return result;
}

// What update_required(published, running) answers: is the published build offered to a module that runs `running`?
bool offered(const char *published, const char *running) { return compare(published, running) > 0; }

void assert_offered(bool expected, const char *published, const char *running, int line) {
    char message[160];
    snprintf(message, sizeof(message), "%s offered to a module on %s", published, running);
    UNITY_TEST_ASSERT(offered(published, running) == expected, line, message);
}

#define OFFERED(published, running) assert_offered(true, published, running, __LINE__)
#define NOT_OFFERED(published, running) assert_offered(false, published, running, __LINE__)

} // namespace

void test_releases_order_by_their_build_number() {
    OFFERED("v1.10.0-mateuino2", "v1.10.0-mateuino1");
    NOT_OFFERED("v1.10.0-mateuino1", "v1.10.0-mateuino2");
    // Digit runs compare as numbers, not as text.
    OFFERED("v1.10.0-mateuino10", "v1.10.0-mateuino9");
    NOT_OFFERED("v1.10.0-mateuino9", "v1.10.0-mateuino10");
}

void test_a_new_upstream_base_is_above_every_build_on_the_old_one() {
    OFFERED("v1.11.0-mateuino1", "v1.10.0-mateuino9");
    OFFERED("v1.11.0-mateuino1", "v1.10.0-mateuino9-40-gabcdef1");
    NOT_OFFERED("v1.10.0-mateuino9-40-gabcdef1", "v1.11.0-mateuino1");
}

void test_a_build_after_a_tag_is_above_the_tag_and_below_the_next() {
    const char *after = "v1.10.0-mateuino1-3-g8edc163";
    NOT_OFFERED("v1.10.0-mateuino1", after); // the release it has already passed
    OFFERED(after, "v1.10.0-mateuino1");
    OFFERED("v1.10.0-mateuino2", after);
}

void test_builds_after_a_tag_order_by_their_distance_not_their_hash() {
    // Hashes chosen to sort the other way as text.
    OFFERED("v1.10.0-mateuino1-12-g0000000", "v1.10.0-mateuino1-3-gfffffff");
    NOT_OFFERED("v1.10.0-mateuino1-3-gfffffff", "v1.10.0-mateuino1-12-g0000000");
    // 10 above 9: numbers, not text.
    OFFERED("v1.10.0-mateuino1-10-gaaaaaaa", "v1.10.0-mateuino1-9-gbbbbbbb");
    // A hash that starts with a digit or with a letter makes no difference.
    OFFERED("v1.10.0-mateuino1-4-g1234567", "v1.10.0-mateuino1-3-gabcdef0");
    OFFERED("v1.10.0-mateuino1-4-gabcdef0", "v1.10.0-mateuino1-3-g1234567");
}

void test_a_dirty_build_is_above_its_commit_and_below_the_next() {
    OFFERED("v1.10.0-mateuino1-3-g8edc163-dirty", "v1.10.0-mateuino1-3-g8edc163");
    OFFERED("v1.10.0-mateuino1-4-g0000000", "v1.10.0-mateuino1-3-g8edc163-dirty");
    OFFERED("v1.10.0-mateuino1-dirty", "v1.10.0-mateuino1");
    OFFERED("v1.10.0-mateuino2", "v1.10.0-mateuino1-dirty");
}

void test_the_same_build_is_not_offered_again() {
    NOT_OFFERED("v1.10.0-mateuino1", "v1.10.0-mateuino1");
    NOT_OFFERED("v1.10.0-mateuino1-12-g86e934a", "v1.10.0-mateuino1-12-g86e934a");
    NOT_OFFERED("v0.0.0-g8edc163", "v0.0.0-g8edc163");
}

void test_test_builds_order_by_hash_text_so_they_are_installed_by_tag() {
    // The same upstream number and a hash: the comparison says nothing about age between two test builds, so the module
    // does not rely on it for them (fork/lib/gm_update/src/OtaTag.h).
    OFFERED("v1.10.0-gfedcba9", "v1.10.0-g1a2b3c4");
    NOT_OFFERED("v1.10.0-g1a2b3c4", "v1.10.0-gfedcba9");
}

void test_a_release_is_above_every_test_build_of_its_base() {
    // The release word starts with a letter after 'g' (ADR 40), so whatever a test build's hash, the release is above it.
    OFFERED("v1.10.0-mateuino1", "v1.10.0-g1a2b3c4");
    OFFERED("v1.10.0-mateuino1", "v1.10.0-gfedcba9");
    OFFERED("v1.10.0-mateuino1", "v1.10.0-gffffff0");
    NOT_OFFERED("v1.10.0-gfedcba9", "v1.10.0-mateuino1");
}

void test_the_first_mateuino_release_is_above_the_retired_gaggifree_ones() {
    // A module that still runs one of the first four releases (named "gaggifree" until 2026-12-11) is offered the first
    // MateUino release of the same upstream base: the word sorts after, and no build number is compared.
    OFFERED("v1.10.0-mateuino1", "v1.10.0-gaggifree4");
    OFFERED("v1.10.0-mateuino1", "v1.10.0-gaggifree10");
    OFFERED("v1.10.0-mateuino1", "v1.10.0-gaggifree4-3-g1a2b3c4");
    OFFERED("v1.10.0-mateuino1", "v1.10.0-gaggifree4-3-g1a2b3c4-dirty");
    NOT_OFFERED("v1.10.0-gaggifree4", "v1.10.0-mateuino1");
}

void test_every_release_is_above_an_untagged_build() {
    // A module on an untagged build such as v0.0.0-g8edc163 is offered the first release.
    OFFERED("v1.10.0-mateuino1", "v0.0.0-g8edc163");
    OFFERED("v1.10.0-mateuino1", "v0.0.0-g8edc163-dirty");
    NOT_OFFERED("v0.0.0-gfffffff", "v1.10.0-mateuino1");
}

void test_untagged_builds_order_by_hash_text_not_by_age() {
    // Without a tag the only difference is the hash, and the parser ranks a digit below a letter and compares digit runs
    // as numbers. Which of two commits is "newer" is then an accident of their hashes.
    OFFERED("v0.0.0-gabcdef1", "v0.0.0-g8edc163");
    NOT_OFFERED("v0.0.0-g8edc163", "v0.0.0-gabcdef1");
    OFFERED("v0.0.0-g9000000", "v0.0.0-g0999999");
}

void test_builds_after_an_upstream_tag_are_below_the_forks_releases() {
    // In a clone with upstream's tags, a build without a fork tag describes itself from upstream's v1.10.0.
    OFFERED("v1.10.0-mateuino1", "v1.10.0-87-g20fc70d");
    NOT_OFFERED("v1.10.0-87-g20fc70d", "v1.10.0-mateuino1");
    // Unlike standard semver, this library ranks a suffixed version above the plain one. Harmless: every fork version
    // carries the suffix, and the module reads the fork's releases only.
    OFFERED("v1.10.0-mateuino1", "v1.10.0");
}

void test_a_stamp_cut_to_23_characters_still_parses() {
    // The controller's stamp crosses J1 in SystemInfo.version (24 bytes), so the module sees at most 23 characters of it
    // and parses them at controller:ready. The stamp of a build after a tag is longer than that.
    const std::vector<std::string> stamps = {"v1.10.0-mateuino1-12-g86e934a", "v1.10.0-mateuino10-123-g86e934a-dirty",
                                             "v12.345.678-mateuino99-1234-g86e934a"};
    for (const std::string &stamp : stamps) {
        const std::string cut = stamp.substr(0, 23);
        semver_t version = from_string(cut.substr(1));
        TEST_ASSERT_TRUE_MESSAGE(version.prerelease != nullptr, cut.c_str());
        semver_free(&version);
    }
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_releases_order_by_their_build_number);
    RUN_TEST(test_a_new_upstream_base_is_above_every_build_on_the_old_one);
    RUN_TEST(test_a_build_after_a_tag_is_above_the_tag_and_below_the_next);
    RUN_TEST(test_builds_after_a_tag_order_by_their_distance_not_their_hash);
    RUN_TEST(test_a_dirty_build_is_above_its_commit_and_below_the_next);
    RUN_TEST(test_the_same_build_is_not_offered_again);
    RUN_TEST(test_test_builds_order_by_hash_text_so_they_are_installed_by_tag);
    RUN_TEST(test_a_release_is_above_every_test_build_of_its_base);
    RUN_TEST(test_the_first_mateuino_release_is_above_the_retired_gaggifree_ones);
    RUN_TEST(test_every_release_is_above_an_untagged_build);
    RUN_TEST(test_untagged_builds_order_by_hash_text_not_by_age);
    RUN_TEST(test_builds_after_an_upstream_tag_are_below_the_forks_releases);
    RUN_TEST(test_a_stamp_cut_to_23_characters_still_parses);
    return UNITY_END();
}
