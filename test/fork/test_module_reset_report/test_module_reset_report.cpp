// The module writes why it last restarted into the controller log, so the reason can be read over Wi-Fi
// (fork/display/ModuleResetReport.h). This suite pins the reason names and the report line's format.
#include <unity.h>

#include <cstring>

#include <ModuleResetReport.h>

void setUp() {}
void tearDown() {}

namespace {

void test_every_reason_has_its_name() {
    TEST_ASSERT_EQUAL_STRING("unknown", gm::moduleResetReasonName(gm::MODULE_RESET_UNKNOWN));
    TEST_ASSERT_EQUAL_STRING("power-on", gm::moduleResetReasonName(gm::MODULE_RESET_POWERON));
    TEST_ASSERT_EQUAL_STRING("external pin", gm::moduleResetReasonName(gm::MODULE_RESET_EXT));
    TEST_ASSERT_EQUAL_STRING("software restart", gm::moduleResetReasonName(gm::MODULE_RESET_SW));
    TEST_ASSERT_EQUAL_STRING("panic", gm::moduleResetReasonName(gm::MODULE_RESET_PANIC));
    TEST_ASSERT_EQUAL_STRING("interrupt watchdog", gm::moduleResetReasonName(gm::MODULE_RESET_INT_WDT));
    TEST_ASSERT_EQUAL_STRING("task watchdog", gm::moduleResetReasonName(gm::MODULE_RESET_TASK_WDT));
    TEST_ASSERT_EQUAL_STRING("other watchdog", gm::moduleResetReasonName(gm::MODULE_RESET_WDT));
    TEST_ASSERT_EQUAL_STRING("deep sleep", gm::moduleResetReasonName(gm::MODULE_RESET_DEEPSLEEP));
    TEST_ASSERT_EQUAL_STRING("brownout", gm::moduleResetReasonName(gm::MODULE_RESET_BROWNOUT));
    TEST_ASSERT_EQUAL_STRING("SDIO", gm::moduleResetReasonName(gm::MODULE_RESET_SDIO));
}

void test_a_reason_from_a_newer_sdk_reads_unknown() {
    TEST_ASSERT_EQUAL_STRING("unknown", gm::moduleResetReasonName(11));
    TEST_ASSERT_EQUAL_STRING("unknown", gm::moduleResetReasonName(-1));
}

void test_no_core_dump() {
    char line[128];
    gm::ModuleCoreDump dump;
    const int length = gm::formatModuleResetReport(line, sizeof(line), gm::MODULE_RESET_BROWNOUT, 15, 14, dump);
    TEST_ASSERT_EQUAL_STRING("reset=brownout (9), cpu0 15, cpu1 14; no core dump", line);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(strlen(line)), length);
}

void test_a_core_dump_with_its_summary() {
    char line[128];
    gm::ModuleCoreDump dump;
    dump.present = true;
    dump.bytes = 9532;
    dump.summarised = true;
    dump.task = "loopTask";
    dump.pc = 0x42001234;
    dump.cause = 28;
    gm::formatModuleResetReport(line, sizeof(line), gm::MODULE_RESET_PANIC, 12, 12, dump);
    TEST_ASSERT_EQUAL_STRING(
        "reset=panic (4), cpu0 12, cpu1 12; core dump 9532 B, task loopTask, pc 0x42001234, cause 28 (read of a bad address)",
        line);
}

void test_the_cause_is_named_or_only_numbered() {
    TEST_ASSERT_EQUAL_STRING(" (stack overflow)", gm::moduleCrashCauseName(65));
    TEST_ASSERT_EQUAL_STRING(" (abort or write to a bad address)", gm::moduleCrashCauseName(29));
    TEST_ASSERT_EQUAL_STRING(" (interrupt watchdog)", gm::moduleCrashCauseName(69));
    TEST_ASSERT_EQUAL_STRING("", gm::moduleCrashCauseName(9));
}

void test_a_core_dump_without_a_summary() {
    char line[128];
    gm::ModuleCoreDump dump;
    dump.present = true;
    dump.bytes = 100;
    gm::formatModuleResetReport(line, sizeof(line), gm::MODULE_RESET_TASK_WDT, 7, 7, dump);
    TEST_ASSERT_EQUAL_STRING("reset=task watchdog (6), cpu0 7, cpu1 7; core dump 100 B (no summary)", line);
}

void test_a_summary_with_no_task_name() {
    char line[128];
    gm::ModuleCoreDump dump;
    dump.present = true;
    dump.bytes = 1;
    dump.summarised = true;
    dump.task = "";
    dump.pc = 1;
    gm::formatModuleResetReport(line, sizeof(line), gm::MODULE_RESET_PANIC, 0, 0, dump);
    TEST_ASSERT_EQUAL_STRING(
        "reset=panic (4), cpu0 0, cpu1 0; core dump 1 B, task ?, pc 0x00000001, cause 0 (illegal instruction)", line);
}

void test_a_line_that_does_not_fit_is_refused() {
    char line[20];
    gm::ModuleCoreDump dump;
    TEST_ASSERT_TRUE(gm::formatModuleResetReport(line, sizeof(line), gm::MODULE_RESET_POWERON, 1, 1, dump) < 0);
    TEST_ASSERT_TRUE(gm::formatModuleResetReport(nullptr, 64, gm::MODULE_RESET_POWERON, 1, 1, dump) < 0);
    char exact[64];
    const int length = gm::formatModuleResetReport(exact, sizeof(exact), gm::MODULE_RESET_POWERON, 1, 1, dump);
    TEST_ASSERT_TRUE(length > 0);
    // One byte short of the terminator: refused, not cut.
    TEST_ASSERT_TRUE(gm::formatModuleResetReport(exact, static_cast<size_t>(length), gm::MODULE_RESET_POWERON, 1, 1, dump) < 0);
    TEST_ASSERT_EQUAL_INT(
        length, gm::formatModuleResetReport(exact, static_cast<size_t>(length) + 1, gm::MODULE_RESET_POWERON, 1, 1, dump));
}

} // namespace

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_every_reason_has_its_name);
    RUN_TEST(test_a_reason_from_a_newer_sdk_reads_unknown);
    RUN_TEST(test_no_core_dump);
    RUN_TEST(test_a_core_dump_with_its_summary);
    RUN_TEST(test_the_cause_is_named_or_only_numbered);
    RUN_TEST(test_a_core_dump_without_a_summary);
    RUN_TEST(test_a_summary_with_no_task_name);
    RUN_TEST(test_a_line_that_does_not_fit_is_refused);
    return UNITY_END();
}
