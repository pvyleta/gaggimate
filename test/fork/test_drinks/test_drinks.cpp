// Pins the drinks rules (fork/display/Drinks.h): the Auto icon, list validation, the default drink, the weight
// adjustment a drink applies to its profile, and what the store keeps of a file and how it spots a stale save.
#include <string>
#include <unity.h>
#include <vector>

#include <Drinks.h>

using namespace drinks;

void setUp() {}
void tearDown() {}

namespace {

Drink make(const char *id, float weight, AfterShot after = AfterShot::None, Icon icon = Icon::Auto) {
    Drink d;
    d.id = id;
    d.name = id;
    d.profileId = "p1";
    d.weightG = weight;
    d.after = after;
    d.icon = icon;
    return d;
}

bool anyProfile(const std::string &id) { return id == "p1" || id == "p2"; }

void test_auto_icon_follows_weight_and_milk() {
    TEST_ASSERT_EQUAL(Icon::Espresso, iconFor(make("a", 36)));
    TEST_ASSERT_EQUAL(Icon::Espresso, iconFor(make("a", 49.9f)));
    TEST_ASSERT_EQUAL(Icon::Lungo, iconFor(make("a", 50)));
    TEST_ASSERT_EQUAL(Icon::Lungo, iconFor(make("a", 110)));
    TEST_ASSERT_EQUAL(Icon::Cappuccino, iconFor(make("a", 110, AfterShot::Steam)));
    TEST_ASSERT_EQUAL(Icon::Espresso, iconFor(make("a", 36, AfterShot::Standby)));
}

void test_auto_icon_uses_the_profile_weight_when_the_drink_keeps_it() {
    TEST_ASSERT_EQUAL(Icon::Lungo, iconFor(make("a", 0), 120));
    TEST_ASSERT_EQUAL(Icon::Espresso, iconFor(make("a", 0), 36));
    TEST_ASSERT_EQUAL(Icon::Espresso, iconFor(make("a", 0), 0)); // a time-based profile
}

void test_a_picked_icon_wins() { TEST_ASSERT_EQUAL(Icon::Mug, iconFor(make("a", 36, AfterShot::Steam, Icon::Mug))); }

void test_icon_and_after_names_round_trip() {
    for (const auto &n : kIconNames)
        TEST_ASSERT_EQUAL(n.icon, iconFromName(iconName(n.icon)));
    TEST_ASSERT_EQUAL(Icon::Auto, iconFromName("teapot"));
    TEST_ASSERT_EQUAL(Icon::Auto, iconFromName(nullptr));
    for (AfterShot a : {AfterShot::None, AfterShot::Steam, AfterShot::Standby})
        TEST_ASSERT_EQUAL(a, afterFromName(afterName(a)));
    TEST_ASSERT_EQUAL(AfterShot::None, afterFromName("dance"));
}

void test_a_good_list_passes() {
    std::vector<Drink> list{make("a", 36), make("b", 0), make("c", 110, AfterShot::Steam)};
    TEST_ASSERT_EQUAL(Error::None, validate(list, anyProfile));
    TEST_ASSERT_EQUAL(Error::None, validate(std::vector<Drink>{}, anyProfile));
}

void test_bad_lists_are_refused() {
    std::vector<Drink> many(kMaxDrinks + 1, make("a", 36));
    for (size_t i = 0; i < many.size(); i++)
        many[i].id = std::to_string(i);
    TEST_ASSERT_EQUAL(Error::TooMany, validate(many, anyProfile));

    TEST_ASSERT_EQUAL(Error::NoId, validate(std::vector<Drink>{make("", 36)}, anyProfile));
    TEST_ASSERT_EQUAL(Error::DuplicateId, validate(std::vector<Drink>{make("a", 36), make("a", 40)}, anyProfile));

    Drink d = make("a", 36);
    d.name = "";
    TEST_ASSERT_EQUAL(Error::NoName, validate(std::vector<Drink>{d}, anyProfile));
    d.name = std::string(kMaxNameLength + 1, 'x');
    TEST_ASSERT_EQUAL(Error::NameTooLong, validate(std::vector<Drink>{d}, anyProfile));
    d.name = std::string(kMaxNameLength, 'x');
    d.name.replace(0, 3, "\xC4\x8D\xC3\xA1"); // two Czech letters, four bytes: still 24 characters, as the web counts
    TEST_ASSERT_EQUAL(kMaxNameLength - 1, utf8Length(d.name));
    d.name += "x";
    TEST_ASSERT_EQUAL(Error::None, validate(std::vector<Drink>{d}, anyProfile));

    d = make("a", 36);
    d.id = std::string(kMaxIdLength + 1, 'i');
    TEST_ASSERT_EQUAL(Error::IdTooLong, validate(std::vector<Drink>{d}, anyProfile));

    d = make("a", 36);
    d.profileId = "gone";
    TEST_ASSERT_EQUAL(Error::UnknownProfile, validate(std::vector<Drink>{d}, anyProfile));

    TEST_ASSERT_EQUAL(Error::BadWeight, validate(std::vector<Drink>{make("a", 4.9f)}, anyProfile));
    TEST_ASSERT_EQUAL(Error::BadWeight, validate(std::vector<Drink>{make("a", 500.1f)}, anyProfile));
    TEST_ASSERT_EQUAL(Error::BadWeight, validate(std::vector<Drink>{make("a", -1)}, anyProfile));

    d = make("a", 36);
    d.steamTimeoutMin = 0;
    TEST_ASSERT_EQUAL(Error::BadTimeout, validate(std::vector<Drink>{d}, anyProfile));
    d.steamTimeoutMin = kMaxSteamTimeoutMin + 1;
    TEST_ASSERT_EQUAL(Error::BadTimeout, validate(std::vector<Drink>{d}, anyProfile));
}

void test_every_error_has_a_text() {
    for (int e = 1; e <= static_cast<int>(Error::WriteFailed); e++)
        TEST_ASSERT_TRUE(std::strlen(errorText(static_cast<Error>(e))) > 0);
}

void test_index_falls_back_to_the_default() {
    std::vector<Drink> list{make("a", 36), make("b", 40)};
    TEST_ASSERT_EQUAL(1, indexOf(list, "b"));
    TEST_ASSERT_EQUAL(0, indexOf(list, "gone"));
    TEST_ASSERT_EQUAL(-1, indexOf(std::vector<Drink>{}, "a"));
}

void test_weight_adjustment() {
    TEST_ASSERT_EQUAL_FLOAT(74.0f, weightAdjustment(make("a", 110), 36));
    TEST_ASSERT_EQUAL_FLOAT(-4.0f, weightAdjustment(make("a", 32), 36));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, weightAdjustment(make("a", 0), 36)); // keeps the profile's end
    TEST_ASSERT_EQUAL_FLOAT(0.0f, weightAdjustment(make("a", 36), 0)); // a profile that ends on time
}

void test_a_name_is_cut_on_a_character_boundary() {
    const std::string czech = "\xC4\x8D\xC3\xA1j"; // three characters in five bytes
    TEST_ASSERT_EQUAL_STRING("\xC4\x8D", utf8Prefix(czech, 1).c_str());
    TEST_ASSERT_EQUAL_STRING("\xC4\x8D\xC3\xA1", utf8Prefix(czech, 2).c_str());
    TEST_ASSERT_EQUAL_STRING(czech.c_str(), utf8Prefix(czech, 3).c_str());
    TEST_ASSERT_EQUAL_STRING(czech.c_str(), utf8Prefix(czech, 30).c_str());
    TEST_ASSERT_EQUAL(3u, utf8Length(czech));
}

void test_a_file_keeps_its_good_drinks() {
    Drink wide = make("b", 36);
    wide.steamTimeoutMin = 45; // as a newer build with wider limits might write
    Drink gone = make("c", 36);
    gone.profileId = "deleted";
    const auto kept = keepValid(std::vector<Drink>{make("a", 36), wide, gone, make("a", 40), make("d", 18)}, anyProfile);
    TEST_ASSERT_EQUAL(2u, kept.size());
    TEST_ASSERT_EQUAL_STRING("a", kept[0].id.c_str());
    TEST_ASSERT_EQUAL_FLOAT(36.0f, kept[0].weightG); // the first of two with one id
    TEST_ASSERT_EQUAL_STRING("d", kept[1].id.c_str());
    TEST_ASSERT_EQUAL(0u, keepValid(std::vector<Drink>{gone}, anyProfile).size());
}

void test_the_revision_follows_the_content() {
    const std::vector<Drink> list{make("a", 36), make("b", 40)};
    TEST_ASSERT_EQUAL_UINT32(revision(list), revision(std::vector<Drink>{make("a", 36), make("b", 40)}));
    std::vector<Drink> changed = list;
    changed[1].weightG = 41;
    TEST_ASSERT_NOT_EQUAL(revision(list), revision(changed));
    changed = list;
    changed[0].steamTimeoutMin = 11;
    TEST_ASSERT_NOT_EQUAL(revision(list), revision(changed));
    TEST_ASSERT_NOT_EQUAL(revision(list), revision(std::vector<Drink>{make("b", 40), make("a", 36)})); // the order too
    TEST_ASSERT_NOT_EQUAL(revision(list), revision(std::vector<Drink>{}));
}

} // namespace

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_auto_icon_follows_weight_and_milk);
    RUN_TEST(test_auto_icon_uses_the_profile_weight_when_the_drink_keeps_it);
    RUN_TEST(test_a_picked_icon_wins);
    RUN_TEST(test_icon_and_after_names_round_trip);
    RUN_TEST(test_a_good_list_passes);
    RUN_TEST(test_bad_lists_are_refused);
    RUN_TEST(test_every_error_has_a_text);
    RUN_TEST(test_index_falls_back_to_the_default);
    RUN_TEST(test_weight_adjustment);
    RUN_TEST(test_a_name_is_cut_on_a_character_boundary);
    RUN_TEST(test_a_file_keeps_its_good_drinks);
    RUN_TEST(test_the_revision_follows_the_content);
    return UNITY_END();
}
