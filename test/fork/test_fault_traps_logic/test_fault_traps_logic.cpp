// Unit tests: the pure parts of the STM32 build's fault traps (fork/stm32/lib/runtime/src/gm_fault_traps_logic.h): the MPU
// region encodings, where the stack guards lie, which guard a fault hit, and the stack margin the diagnostics report.
// Host-side, no device headers: pio test -e native -f fork/test_fault_traps_logic.

#include <unity.h>

#include <stdint.h>
#include <string.h>

#include <gm_fault_traps_logic.cpp> // the code under test, built into this test program
#include <gm_fault_traps_logic.h>

namespace ft = gm_fault_traps;

void setUp() {}
void tearDown() {}

// ---- Region encodings ----------------------------------------------------------------------------------------------------
void test_the_size_field_is_log2_minus_one_for_powers_of_two() {
    TEST_ASSERT_EQUAL_UINT32(4, ft::sizeField(32));                 // the smallest region
    TEST_ASSERT_EQUAL_UINT32(9, ft::sizeField(1024));               // 1 KB
    TEST_ASSERT_EQUAL_UINT32(26, ft::sizeField(0x08000000u));       // 128 MB
    TEST_ASSERT_EQUAL_UINT32(28, ft::sizeField(0x20000000u));       // 512 MB
    TEST_ASSERT_EQUAL_UINT32(31, ft::sizeField(uint64_t{1} << 32)); // the whole 4 GB
}

void test_sizes_the_mpu_cannot_describe_have_no_size_field() {
    TEST_ASSERT_EQUAL_UINT32(0, ft::sizeField(0));
    TEST_ASSERT_EQUAL_UINT32(0, ft::sizeField(16)); // below 32 B
    TEST_ASSERT_EQUAL_UINT32(0, ft::sizeField(48)); // not a power of two
    TEST_ASSERT_EQUAL_UINT32(0, ft::sizeField(1000));
    TEST_ASSERT_EQUAL_UINT32(0, ft::sizeField((uint64_t{1} << 32) * 2));
}

void test_a_region_must_be_aligned_to_its_size() {
    TEST_ASSERT_TRUE(ft::regionValid(0x2001FC00u, 32));
    TEST_ASSERT_TRUE(ft::regionValid(0x20000000u, 0x20000000u));
    TEST_ASSERT_FALSE(ft::regionValid(0x2001FC10u, 32)); // 16 B off
    TEST_ASSERT_FALSE(ft::regionValid(0x20010000u, 0x20000000u));
    TEST_ASSERT_FALSE(ft::regionValid(0xF0000000u, 0x20000000u)); // runs past 4 GB
    TEST_ASSERT_FALSE(ft::regionValid(0x20000000u, 48));
}

// The values the firmware writes, checked bit by bit against ARMv7-M's MPU_RASR layout: XN bit 28, AP bits 26:24, TEX bits
// 21:19, S 18, C 17, B 16, SIZE bits 5:1, ENABLE bit 0.
void test_a_guard_is_no_access_and_execute_never() {
    TEST_ASSERT_EQUAL_HEX32(0x10000009u, ft::noAccessRasr(32));
    TEST_ASSERT_EQUAL_HEX32(0x10000035u, ft::noAccessRasr(ft::NULL_GUARD_BYTES));
}

void test_the_sram_region_keeps_the_default_attributes_but_never_executes() {
    // XN, AP 3 (read and write), TEX 1 with C and B (normal memory, write-back, write and read allocate, as the default map
    // describes SRAM), not shared, SIZE 28 (512 MB), enabled.
    TEST_ASSERT_EQUAL_HEX32(0x130B0039u, ft::sramNoExecuteRasr(ft::SRAM_AREA_BYTES));
}

void test_the_region_map_covers_what_it_says() {
    TEST_ASSERT_EQUAL_HEX32(0x20000000u, ft::SRAM_AREA_BASE);
    TEST_ASSERT_EQUAL_HEX32(0x3FFFFFFFu, static_cast<uint32_t>(ft::SRAM_AREA_BASE + ft::SRAM_AREA_BYTES - 1u));
    TEST_ASSERT_EQUAL_HEX32(0x00000000u, ft::NULL_GUARD_BASE);
    TEST_ASSERT_EQUAL_HEX32(0x08000000u, static_cast<uint32_t>(ft::NULL_GUARD_BASE + ft::NULL_GUARD_BYTES)); // up to flash
    // The guards inside SRAM must win over the SRAM region: the higher region number decides.
    TEST_ASSERT_TRUE(ft::REGION_MAIN_STACK > ft::REGION_SRAM);
    TEST_ASSERT_TRUE(ft::REGION_TASK_STACK > ft::REGION_SRAM);
    TEST_ASSERT_TRUE(ft::REGIONS_USED <= 8); // the Cortex-M4's MPU
}

// ---- The task guard ------------------------------------------------------------------------------------------------------
void test_the_task_guard_sits_above_the_checked_bytes_on_a_32_byte_boundary() {
    // malloc hands out 8-byte aligned stacks: every 8-byte offset within a 32-byte line.
    for (uintptr_t low = 0x20008000u; low < 0x20008020u; low += 8u) {
        const uintptr_t guard = ft::taskGuardBase(low);
        TEST_ASSERT_EQUAL_UINT32(0, guard % ft::GUARD_BYTES);
        TEST_ASSERT_TRUE_MESSAGE(guard >= low + ft::CHECK_BYTES, "the guard covers the bytes FreeRTOS checks");
        TEST_ASSERT_TRUE_MESSAGE(guard < low + ft::CHECK_BYTES + ft::GUARD_BYTES, "the guard is higher than it needs to be");
        const uintptr_t lost = ft::taskUsableLow(low) - low;
        TEST_ASSERT_TRUE(lost >= 48u && lost <= 72u);
    }
    TEST_ASSERT_EQUAL_HEX32(0x20008020u, ft::taskGuardBase(0x20008000u));
    TEST_ASSERT_EQUAL_HEX32(0x20008020u, ft::taskGuardBase(0x20008010u)); // exactly CHECK_BYTES below a boundary
    TEST_ASSERT_EQUAL_HEX32(0x20008040u, ft::taskGuardBase(0x20008018u));
}

void test_the_main_guard_is_the_bottom_of_the_reserved_main_stack() {
    TEST_ASSERT_EQUAL_HEX32(0x2001FC00u, ft::mainGuardBase(0x20020000u, 0x400u)); // the BlackPill's _estack, _Min_Stack_Size
    TEST_ASSERT_EQUAL_HEX32(0, ft::mainGuardBase(0x20020000u, 0x3F0u));           // not on a 32-byte boundary: no guard
    TEST_ASSERT_EQUAL_HEX32(0, ft::mainGuardBase(0x20020000u, 32u));              // a guard would take the whole stack
}

// ---- Which guard a fault hit -----------------------------------------------------------------------------------------------
void test_a_refused_store_in_a_guard_names_that_guard() {
    const uintptr_t task = 0x20009A40u, main = 0x2001FC00u;
    const uint32_t refused = ft::CFSR_DACCVIOL | ft::CFSR_MMARVALID;
    TEST_ASSERT_TRUE(ft::guardHit(refused, 0x20009A40u, task, main) == ft::Guard::TASK);
    TEST_ASSERT_TRUE(ft::guardHit(refused | ft::CFSR_MSTKERR, 0x20009A5Cu, task, main) == ft::Guard::TASK);
    TEST_ASSERT_TRUE(ft::guardHit(refused, 0x2001FC1Fu, task, main) == ft::Guard::MAIN);
    TEST_ASSERT_TRUE(ft::guardHit(refused, 0x2001FC20u, task, main) == ft::Guard::NONE); // just above the guard
    TEST_ASSERT_TRUE(ft::guardHit(refused, 0x20009A3Fu, task, main) == ft::Guard::NONE); // just below
    TEST_ASSERT_TRUE(ft::guardHit(refused, 0x00000000u, task, main) == ft::Guard::NONE); // the null guard
}

void test_only_a_valid_data_address_can_name_a_guard() {
    const uintptr_t task = 0x20009A40u, main = 0x2001FC00u;
    TEST_ASSERT_TRUE(ft::guardHit(ft::CFSR_DACCVIOL, 0x20009A40u, task, main) == ft::Guard::NONE); // MMFAR not valid
    TEST_ASSERT_TRUE(ft::guardHit(ft::CFSR_IACCVIOL | ft::CFSR_MMARVALID, 0x20009A40u, task, main) == ft::Guard::NONE);
    TEST_ASSERT_TRUE(ft::guardHit(ft::CFSR_DIVBYZERO, 0x20009A40u, task, main) == ft::Guard::NONE);
    TEST_ASSERT_TRUE(ft::guardHit(ft::CFSR_DACCVIOL | ft::CFSR_MMARVALID, 0x20009A40u, 0, 0) == ft::Guard::NONE); // no guards
}

// ---- The diagnostics' margin ---------------------------------------------------------------------------------------------
void test_the_margin_counts_the_fill_above_the_guard_only() {
    alignas(32) uint8_t stack[256];
    memset(stack, ft::STACK_FILL_BYTE, sizeof(stack));
    const uintptr_t low = reinterpret_cast<uintptr_t>(stack);
    const uint32_t usable = ft::usableBytes(low, sizeof(stack));
    TEST_ASSERT_EQUAL_UINT32(sizeof(stack) - (ft::taskUsableLow(low) - low), usable);
    const volatile uint8_t *from = reinterpret_cast<const volatile uint8_t *>(ft::taskUsableLow(low));
    TEST_ASSERT_EQUAL_UINT32(usable, ft::untouchedBytes(from, usable, ft::STACK_FILL_BYTE)); // never used
    stack[sizeof(stack) - 1u - 100u] = 0;                                                    // the deepest write so far
    TEST_ASSERT_EQUAL_UINT32(usable - 101u, ft::untouchedBytes(from, usable, ft::STACK_FILL_BYTE));
    stack[ft::taskUsableLow(low) - low] = 0; // the first usable byte: no margin left
    TEST_ASSERT_EQUAL_UINT32(0, ft::untouchedBytes(from, usable, ft::STACK_FILL_BYTE));
}

void test_a_stack_too_small_for_a_guard_has_no_usable_bytes() {
    TEST_ASSERT_EQUAL_UINT32(0, ft::usableBytes(0x20008000u, 64));
    TEST_ASSERT_EQUAL_UINT32(1, ft::usableBytes(0x20008000u, 65)); // guard 0x20008020 to 0x2000803F, usable from 0x20008040
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_the_size_field_is_log2_minus_one_for_powers_of_two);
    RUN_TEST(test_sizes_the_mpu_cannot_describe_have_no_size_field);
    RUN_TEST(test_a_region_must_be_aligned_to_its_size);
    RUN_TEST(test_a_guard_is_no_access_and_execute_never);
    RUN_TEST(test_the_sram_region_keeps_the_default_attributes_but_never_executes);
    RUN_TEST(test_the_region_map_covers_what_it_says);
    RUN_TEST(test_the_task_guard_sits_above_the_checked_bytes_on_a_32_byte_boundary);
    RUN_TEST(test_the_main_guard_is_the_bottom_of_the_reserved_main_stack);
    RUN_TEST(test_a_refused_store_in_a_guard_names_that_guard);
    RUN_TEST(test_only_a_valid_data_address_can_name_a_guard);
    RUN_TEST(test_the_margin_counts_the_fill_above_the_guard_only);
    RUN_TEST(test_a_stack_too_small_for_a_guard_has_no_usable_bytes);
    return UNITY_END();
}
