// Pins the rules for installing a release by its tag (fork/lib/gm_update/src/OtaTag.h): which tags may reach the download URL,
// which builds are offered a release, when an install may start, and the single-writer claim on the update (UpdateClaim.h).

#include <unity.h>

#include "OtaTag.h"
#include "UpdateClaim.h"

using namespace gm_ota;

void setUp() {}
void tearDown() {}

void test_the_fork_tags_are_installable() {
    TEST_ASSERT_TRUE(isInstallableTag("v1.10.0-g1a2b3c4"));
    TEST_ASSERT_TRUE(isInstallableTag("v1.10.0-gabcdef0"));
    TEST_ASSERT_TRUE(isInstallableTag("v1.10.0-mateuino1"));
    TEST_ASSERT_TRUE(isInstallableTag("v12.0.3-mateuino10"));
}

void test_any_other_release_name_is_installable_too() {
    const char *accepted[] = {
        "v1.10.0",                      // upstream's stable name
        "nightly",                      // upstream's moving nightly tag
        "v1.10.0-12-g1a2b3c4",          // upstream's nightly version string
        "v1.10.0-gaggifree4",           // a retired word (ADR 40)
        "v1.11.0-espresso1",            // a word that may come next
        "v1.11.0-alpha1",               // a word that sorts before the 'g' of test builds
        "v1.10.0-MateUino1",            // upper case
        "v1.11.0-rc.1",                 // semver's dotted pre-release
        "v1.10.0-mateuino1-3-g1a2b3c4", // no release has that name: the download fails and the module keeps its build
        "v1.10.0-g1a2b3c4-dirty",
        "release_2",
        "v1.10.0-mateuino1111111111111111", // 32 characters
    };
    for (const char *tag : accepted)
        TEST_ASSERT_TRUE_MESSAGE(isInstallableTag(tag), tag);
}

void test_nothing_leaves_its_path_segment_in_the_download_url() {
    const char *refused[] = {
        "",
        ".",
        "..",
        "-v1.10.0",
        "_v1.10.0",
        "v1.10.0-g1a2b3c4/",
        "v1.10.0-g1a2b3c4/x",
        "v1.10.0-g1a2b3c4?x=1",
        "v1.10.0-g1a2b3c4#x",
        "v1.10.0-g1a2b3c4%2F",
        "v1.10.0-g1a2b3c4\\x",
        "v1.10.0-g1a2b3c4 ",
        "v1.10.0-g1a2b3c4\n",
        "v1.10.0-../../../other/repo",
        "../v1.10.0-g1a2b3c4",
        "v1.10.0-mateuino11111111111111111", // 33 characters
    };
    for (const char *tag : refused)
        TEST_ASSERT_FALSE_MESSAGE(isInstallableTag(tag), tag);
    TEST_ASSERT_FALSE(isInstallableTag(nullptr));
}

void test_a_test_build_is_always_offered_the_latest_release() {
    // Whatever upstream's comparison says: it orders a commit hash by its text, and a word before 'g' below every hash.
    TEST_ASSERT_TRUE(offered("g1a2b3c4", "mateuino1", false));
    TEST_ASSERT_TRUE(offered("gfedcba9", "mateuino1", true));
    TEST_ASSERT_TRUE(offered("g1a2b3c4", "alpha1", false));
    TEST_ASSERT_TRUE(offered("g1a2b3c4", "12-g7654321", false)); // upstream's nightly shape
    TEST_ASSERT_TRUE(offered("g1a2b3c4", nullptr, false));       // a plain v1.11.0
}

void test_a_test_build_is_not_offered_another_test_build() {
    TEST_ASSERT_FALSE(offered("g1a2b3c4", "g7654321", true));
    TEST_ASSERT_FALSE(offered("g1a2b3c4", "g7654321", false));
}

void test_other_builds_keep_upstreams_comparison() {
    TEST_ASSERT_TRUE(offered("mateuino1", "mateuino2", true));
    TEST_ASSERT_FALSE(offered("mateuino2", "mateuino1", false));
    TEST_ASSERT_TRUE(offered("mateuino1-3-g1a2b3c4", "mateuino2", true));
    TEST_ASSERT_FALSE(offered("mateuino3", "alpha1", false));
    TEST_ASSERT_FALSE(offered(nullptr, "mateuino1", false));
}

void test_an_install_needs_an_idle_machine_in_standby() {
    TEST_ASSERT_TRUE(installAllowed(true, false, false, false));
    TEST_ASSERT_FALSE(installAllowed(false, false, false, false)); // brew, steam, water or grind
    TEST_ASSERT_FALSE(installAllowed(true, true, false, false));   // a process runs
    TEST_ASSERT_FALSE(installAllowed(true, false, true, false));   // autotune
    TEST_ASSERT_FALSE(installAllowed(true, false, false, true));   // another update, the controller's included
}

void test_one_writer_at_a_time() {
    TEST_ASSERT_TRUE(UpdateClaim::take());
    TEST_ASSERT_FALSE(UpdateClaim::take()); // the other updater, or a second request
    UpdateClaim::release();
    TEST_ASSERT_TRUE(UpdateClaim::take());
    UpdateClaim::release();
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_the_fork_tags_are_installable);
    RUN_TEST(test_any_other_release_name_is_installable_too);
    RUN_TEST(test_nothing_leaves_its_path_segment_in_the_download_url);
    RUN_TEST(test_a_test_build_is_always_offered_the_latest_release);
    RUN_TEST(test_a_test_build_is_not_offered_another_test_build);
    RUN_TEST(test_other_builds_keep_upstreams_comparison);
    RUN_TEST(test_an_install_needs_an_idle_machine_in_standby);
    RUN_TEST(test_one_writer_at_a_time);
    return UNITY_END();
}
