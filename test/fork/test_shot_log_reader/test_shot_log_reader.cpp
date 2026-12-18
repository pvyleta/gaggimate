// Pins how the wide display reads the shot history plugin's files (fork/display/ShotLogReader.h).
#include <cstring>
#include <unity.h>
#include <vector>

#include <ShotLogReader.h>

using namespace shot_log;

void setUp() {}
void tearDown() {}

static ShotIndexEntry entry(uint32_t id, uint8_t flags, const char *profile) {
    ShotIndexEntry e{};
    e.id = id;
    e.timestamp = 1800000000u + id;
    e.duration = 27000;
    e.volume = 364;
    e.maxPressure = 91;
    e.flags = flags;
    std::strncpy(e.profileName, profile, sizeof(e.profileName));
    return e;
}

void test_the_newest_kept_shots_come_first() {
    std::vector<ShotIndexEntry> entries = {entry(1, SHOT_FLAG_COMPLETED, "A"),
                                           entry(2, SHOT_FLAG_COMPLETED | SHOT_FLAG_DELETED, "B"), entry(3, 0, "C"),
                                           entry(4, SHOT_FLAG_COMPLETED, "D"), entry(5, SHOT_FLAG_COMPLETED, "E")};
    auto shots = shotsFromEntries(reinterpret_cast<const uint8_t *>(entries.data()), entries.size(), 2);
    TEST_ASSERT_EQUAL(2, shots.size());
    TEST_ASSERT_EQUAL_UINT32(5, shots[0].id);
    TEST_ASSERT_EQUAL_STRING("D", shots[1].profile.c_str());
    TEST_ASSERT_EQUAL_FLOAT(36.4f, shots[1].weight);
    TEST_ASSERT_EQUAL_FLOAT(9.1f, shots[1].maxPressure);
    shots = shotsFromEntries(reinterpret_cast<const uint8_t *>(entries.data()), entries.size(), 10);
    TEST_ASSERT_EQUAL(3, shots.size());
}

void test_a_full_length_profile_name_ends() {
    ShotIndexEntry e = entry(1, SHOT_FLAG_COMPLETED, "");
    std::memset(e.profileName, 'x', sizeof(e.profileName));
    auto shots = shotsFromEntries(reinterpret_cast<const uint8_t *>(&e), 1, 1);
    TEST_ASSERT_EQUAL(sizeof(e.profileName), shots[0].profile.size());
}

void test_an_index_header_is_checked() {
    ShotIndexHeader h{SHOT_INDEX_MAGIC, SHOT_INDEX_VERSION, SHOT_INDEX_ENTRY_SIZE, 3, 4, {}};
    ShotIndexHeader out;
    TEST_ASSERT_TRUE(readIndexHeader(reinterpret_cast<const uint8_t *>(&h), sizeof(h), out));
    TEST_ASSERT_EQUAL_UINT32(3, out.entryCount);
    h.magic = 0;
    TEST_ASSERT_FALSE(readIndexHeader(reinterpret_cast<const uint8_t *>(&h), sizeof(h), out));
}

static std::vector<uint8_t> shotFile(uint8_t version, bool scale) {
    ShotLogHeader h{};
    h.magic = SHOT_LOG_MAGIC;
    h.version = version;
    h.reserved0 = SHOT_LOG_SAMPLE_SIZE;
    h.headerSize = SHOT_LOG_HEADER_SIZE;
    std::vector<uint8_t> out(reinterpret_cast<uint8_t *>(&h), reinterpret_cast<uint8_t *>(&h) + sizeof(h));
    for (uint32_t i = 0; i < 3; i++) {
        ShotLogSample s{};
        s.t = i * 250;
        s.cp = 90;
        s.pf = 150;
        s.v = 100 * i;
        s.ev = 50 * i;
        s.ct = 930;
        // Version 7 files mark a connected Bluetooth scale with another bit.
        const uint16_t scaleBit = version >= 8 ? SYSTEM_INFO_ACTIVE_SCALE_CONNECTED : SYSTEM_INFO_BLUETOOTH_SCALE_CONNECTED;
        s.si = scale ? scaleBit : 0;
        const auto *b = reinterpret_cast<uint8_t *>(&s);
        out.insert(out.end(), b, b + sizeof(s));
    }
    out.push_back(0); // a sample cut short by a write still in progress
    return out;
}

void test_a_shot_reads_into_a_trace() {
    shot_trace::Trace trace;
    auto file = shotFile(SHOT_LOG_VERSION, true);
    TEST_ASSERT_TRUE(readTrace(file.data(), file.size(), trace));
    TEST_ASSERT_EQUAL(3, trace.samples().size());
    TEST_ASSERT_EQUAL_FLOAT(9.0f, trace.samples()[1].pressure);
    TEST_ASSERT_EQUAL_FLOAT(1.5f, trace.samples()[1].flow);
    TEST_ASSERT_EQUAL_FLOAT(20.0f, trace.samples()[2].weight);
    file = shotFile(SHOT_LOG_VERSION, false);
    TEST_ASSERT_TRUE(readTrace(file.data(), file.size(), trace));
    TEST_ASSERT_EQUAL_FLOAT(10.0f, trace.samples()[2].weight); // the estimate, without a scale
    file = shotFile(7, true);
    TEST_ASSERT_TRUE(readTrace(file.data(), file.size(), trace));
    TEST_ASSERT_EQUAL_FLOAT(20.0f, trace.samples()[2].weight);
}

void test_old_or_foreign_files_are_refused() {
    shot_trace::Trace trace;
    auto file = shotFile(6, true);
    TEST_ASSERT_FALSE(readTrace(file.data(), file.size(), trace));
    file = shotFile(SHOT_LOG_VERSION, true);
    file[0] = 0;
    TEST_ASSERT_FALSE(readTrace(file.data(), file.size(), trace));
    TEST_ASSERT_FALSE(readTrace(file.data(), 4, trace));
}

void test_ago_reads_like_a_person() {
    const uint32_t now = 1800000000u;
    TEST_ASSERT_EQUAL_STRING("just now", ago(now - 30, now).c_str());
    TEST_ASSERT_EQUAL_STRING("12 min ago", ago(now - 12 * 60, now).c_str());
    TEST_ASSERT_EQUAL_STRING("3 h ago", ago(now - 3 * 3600, now).c_str());
    TEST_ASSERT_EQUAL_STRING("yesterday", ago(now - 30 * 3600, now).c_str());
    TEST_ASSERT_EQUAL_STRING("5 d ago", ago(now - 5 * 86400, now).c_str());
    TEST_ASSERT_EQUAL_STRING("", ago(0, now).c_str());
    TEST_ASSERT_EQUAL_STRING("", ago(now - 60, 1000).c_str()); // the clock was not set
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_newest_kept_shots_come_first);
    RUN_TEST(test_a_full_length_profile_name_ends);
    RUN_TEST(test_an_index_header_is_checked);
    RUN_TEST(test_a_shot_reads_into_a_trace);
    RUN_TEST(test_old_or_foreign_files_are_refused);
    RUN_TEST(test_ago_reads_like_a_person);
    return UNITY_END();
}
