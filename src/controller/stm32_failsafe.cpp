// STM32 port: every fault path drives the outputs that switch loads (heater, SSR2, pump, valve) to their off level before
// it stops. Untested on hardware.
//
// Entry points, all ending in a stop that does the same (gm_failsafe_stop() or its two twins below):
// - the Cortex-M fault exceptions and NMI, and since T-15 every vector nothing else handles (vector names below);
// - the core's Error_Handler() and _Error_Handler() (redirected in ports/stm32/stm32_compat/src/hal_conf_extra.h);
// - a failed configASSERT and the FreeRTOS stack-overflow and malloc-failed hooks (STM32FreeRTOSConfig.h there);
// - _exit(), where newlib's abort() ends.
// Before this, the core and the FreeRTOS library looped or blinked there with every output at its last level until the
// watchdog reset the chip, if it had been started.
//
// The stop touches no heap, no kernel and no Arduino API, since any of them may be what failed. It masks interrupts and
// writes the GPIO registers first, with the pins from GAGGIUINO_V3_OUTPUTS (GaggiuinoV3Outputs.h) and the core's own pin
// table, both in flash. Only once the outputs are off does it record why it stopped (T-15): the exception number, the fault
// status registers, the stacked PC and LR (or where the stop was called), the stalled task or the overflowing task's name,
// written into the RTC backup registers (gm_postmortem_record(), stm32_postmortem.cpp), still with no heap, no kernel and
// interrupts masked; the next boot reports it over USB. Before it reads anything it cannot trust it turns the MPU off
// (gm_fault_traps.h), so that a stack guard cannot make the stop fault. It does not feed the watchdog: once IWatchdog runs
// (started in setup(), stm32_task_watchdog.cpp), the chip resets within its timeout and boots with the outputs off again. Before
// that (a fault in static constructors, or a clock that does not start) it stays stopped. The task watchdog also ends here when a
// control task stops marking itself alive.
#ifdef GM_PLATFORM_STM32

#include <Arduino.h>
#include <GaggiuinoV3Outputs.h>
#include <gm_failsafe.h>
#include <gm_fault_traps.h>
#include <gm_postmortem.h>

namespace pm = gm_postmortem;

namespace {

// GPIO ports on the F4 sit 0x400 apart from GPIOA, in port order, and their clock enables are consecutive bits from
// GPIOAEN. That lets a port index from the core's pin table become a register address without the core's GPIOPort_list,
// which lives in RAM.
constexpr uint32_t kGpioStride = GPIOB_BASE - GPIOA_BASE;
static_assert(kGpioStride == 0x400u && GPIOC_BASE == GPIOA_BASE + 2u * kGpioStride && GPIOH_BASE == GPIOA_BASE + 7u * kGpioStride,
              "GPIO port addresses are not GPIOA + index * 0x400 on this chip");
static_assert(RCC_AHB1ENR_GPIOCEN == (RCC_AHB1ENR_GPIOAEN << 2) && RCC_AHB1ENR_GPIOHEN == (RCC_AHB1ENR_GPIOAEN << 7),
              "GPIO clock enables are not consecutive bits on this chip");

void driveOutputsOff() {
    for (const GaggiuinoV3Output &out : GAGGIUINO_V3_OUTPUTS) {
        // The same lookup digitalWrite() uses, so this is the pin the controller drives. digitalPin[] is const, in flash.
        const PinName name = digitalPinToPinName(out.pin);
        const uint32_t port = STM_PORT(name);
        if (name == NC || port > 7u)
            continue;
        const uint32_t bit = STM_PIN(name);
        GPIO_TypeDef *const gpio = reinterpret_cast<GPIO_TypeDef *>(GPIOA_BASE + port * kGpioStride);

        // A fault before setup() can find the port clock still off, and then the writes below would be lost.
        RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN << port;
        (void)RCC->AHB1ENR; // read back: the port answers two cycles after its clock is enabled
        // Output data first, then push-pull, then output mode, so the pin never drives the on level. The mode write also
        // takes the pin back from a timer or from JTAG (PA15 is JTDI after reset), where the data register has no effect.
        gpio->BSRR = out.onLevel ? (1u << (bit + 16u)) : (1u << bit); // upper half resets the pin, lower half sets it
        gpio->OTYPER &= ~(1u << bit);
        gpio->MODER = (gpio->MODER & ~(3u << (2u * bit))) | (1u << (2u * bit));
    }
}

// Reads of memory the stop cannot trust (a stacked frame, a task name) stay inside RAM, where they cannot fault.
uintptr_t ramLow() { return SRAM1_BASE; }
uintptr_t ramHigh() { return reinterpret_cast<uintptr_t>(&_estack); }

// What every stop records: the exception being handled (0 in a task), the fault status registers and the uptime. Register
// reads and one RAM read (the HAL tick).
pm::Stop baseStop(uint32_t reason) {
    pm::Stop stop;
    stop.reason = reason;
    stop.ipsr = __get_IPSR();
    stop.cfsr = SCB->CFSR;
    stop.hfsr = SCB->HFSR;
    stop.mmfar = SCB->MMFAR;
    stop.bfar = SCB->BFAR;
    stop.uptimeMs = uwTick;
    return stop;
}

// The end of every stop: write the record, then keep the outputs off. No watchdog reload.
[[noreturn]] __attribute__((noinline)) void recordAndSpin(const pm::Stop &stop) {
    gm_postmortem_record(stop);
    for (;;)
        driveOutputsOff();
}

// A return address without its Thumb bit: the instruction after the call.
inline uint32_t returnAddress(void *address) { return reinterpret_cast<uintptr_t>(address) & ~1u; }

} // namespace

// For a debugger: which entry stopped the controller (GM_FAULT_* in gm_failsafe.h). Zeroed again by the reset; the post-mortem
// record (T-15) keeps it across.
extern "C" {
volatile uint32_t gm_fault_reason = 0;
extern volatile uint8_t gm_stalled_task; // stm32_task_watchdog.cpp
}

// noinline: one copy, which every C entry below calls.
extern "C" [[noreturn]] __attribute__((noinline)) void gm_failsafe_stop(uint32_t reason) {
    __disable_irq(); // nothing may run after this: the zero-cross interrupt would switch the pump back on
    driveOutputsOff();
    gm_fault_traps_stop();
    gm_fault_reason = reason;
    // T-15, only now that the outputs are off: what the next boot reports.
    pm::Stop stop = baseStop(reason);
    stop.pc = returnAddress(__builtin_return_address(0)); // where the stop was called: the assert, Error_Handler, the hook
    if (reason == GM_FAULT_TASK_STALL)
        stop.detail = gm_stalled_task;
    recordAndSpin(stop);
}

namespace {

// The exception vectors below end here, on the fault stack: `frame` is where the exception stacked r0-r3, r12, LR, PC and
// xPSR (MSP or PSP, picked by EXC_RETURN), `excReturn` the EXC_RETURN value.
[[noreturn]] __attribute__((noinline)) void stopFromException(uint32_t reason, uintptr_t frame, uint32_t excReturn) {
    __disable_irq();
    driveOutputsOff();
    gm_fault_traps_stop();
    gm_fault_reason = reason;
    // T-15, only now that the outputs are off. The frame is read only if it lies in RAM: a stack pointer that a fault damaged
    // must not fault again here. If the exception could not push its frame (a stack guard), what lies there is no PC or LR.
    pm::Stop stop = baseStop(reason);
    stop.detail = excReturn;
    if (pm::frameStacked(stop.cfsr) && pm::frameReadable(frame, ramLow(), ramHigh())) {
        const volatile uint32_t *stacked = reinterpret_cast<const volatile uint32_t *>(frame);
        stop.lr = stacked[pm::FRAME_LR];
        stop.pc = stacked[pm::FRAME_PC];
    }
    // A stack guard names the stack that overflowed: the running task's (its name is read only if it lies in RAM) or the main
    // stack, "msp".
    const char *task = nullptr;
    switch (gm_fault_traps_guard(stop.cfsr, stop.mmfar, &task)) {
    case gm_fault_traps::Guard::TASK:
        if (pm::within(reinterpret_cast<uintptr_t>(task), 8, ramLow(), ramHigh()))
            pm::packName(task, stop.name0, stop.name1);
        break;
    case gm_fault_traps::Guard::MAIN:
        pm::packName("msp", stop.name0, stop.name1);
        break;
    case gm_fault_traps::Guard::NONE:
        break;
    }
    recordAndSpin(stop);
}

} // namespace

// Exceptions run the stop on a stack of their own, so a handler entered with a damaged or exhausted stack has room, and the
// frame the exception stacked (which the stop reads) is not overwritten by the stop's own calls, wherever it lies. (Until
// T-15 the vectors restarted the main stack at its top, which could overwrite a frame stacked by a fault in an interrupt.)
// Nothing returns, so what was on the old stacks no longer matters. The STM32duino FreeRTOS library also defines
// HardFault_Handler, BusFault_Handler and UsageFault_Handler (blinking LED_BUILTIN); scripts/stm32_sources.py renames its
// copies so these are the ones the vector table gets. MemManage_Handler and NMI_Handler replace the startup file's weak
// aliases of its Default_Handler loop. A naked function may only hold basic asm, so the vector picks the stacked frame
// (bit 2 of EXC_RETURN in LR: 0 main stack, 1 process stack), switches MSP to the fault stack and branches to a small C
// function with the frame and EXC_RETURN as its arguments; no memory is read before the outputs are off.
extern "C" {
__attribute__((aligned(8), used)) uint32_t gm_fault_stack[128];
}
static_assert(sizeof(gm_fault_stack) == 512, "the fault vectors below load gm_fault_stack + 512");

#define GM_FAULT_VECTOR(handler, reason)                                                                                         \
    extern "C" [[noreturn]] void handler##_stop(uintptr_t frame, uint32_t excReturn) {                                           \
        stopFromException(reason, frame, excReturn);                                                                             \
    }                                                                                                                            \
    extern "C" __attribute__((naked)) void handler(void) {                                                                       \
        __asm volatile("tst lr, #4\n\t"                                                                                          \
                       "ite eq\n\t"                                                                                              \
                       "mrseq r0, msp\n\t"                                                                                       \
                       "mrsne r0, psp\n\t"                                                                                       \
                       "mov r1, lr\n\t"                                                                                          \
                       "ldr r2, =gm_fault_stack + 512\n\t"                                                                       \
                       "msr msp, r2\n\t"                                                                                         \
                       "b " #handler "_stop\n\t"                                                                                 \
                       ".ltorg");                                                                                                \
    }

GM_FAULT_VECTOR(HardFault_Handler, GM_FAULT_HARD)
GM_FAULT_VECTOR(MemManage_Handler, GM_FAULT_MEMMANAGE)
GM_FAULT_VECTOR(BusFault_Handler, GM_FAULT_BUS)
GM_FAULT_VECTOR(UsageFault_Handler, GM_FAULT_USAGE)
GM_FAULT_VECTOR(NMI_Handler, GM_FAULT_NMI)

// T-15: every vector that nothing in this build handles. Each is a weak alias of the startup file's Default_Handler loop
// (startup_stm32f411xe.s), which would leave the outputs at their last level until the watchdog reset the chip (1.4 to 3.8 s).
// They now enter the stop like a fault; the record's IPSR says which one (16 + IRQ number, 12 for DebugMon). The list is the
// vectors that still pointed at Default_Handler in the T-15 build (arm-none-eabi-nm on firmware.elf): no object or archive in
// the build defines any of them. If a library added later defines one, the link fails with a duplicate symbol (a strong
// definition) or this one wins (a weak one: its interrupt would then stop the controller and say so in the record); either way
// it shows. Strong aliases cost no code.
GM_FAULT_VECTOR(gm_unused_vector, GM_FAULT_UNUSED_VECTOR)
#define GM_UNUSED_VECTOR(name) extern "C" void name(void) __attribute__((alias("gm_unused_vector")));
GM_UNUSED_VECTOR(DebugMon_Handler)
GM_UNUSED_VECTOR(WWDG_IRQHandler)
GM_UNUSED_VECTOR(PVD_IRQHandler)
GM_UNUSED_VECTOR(TAMP_STAMP_IRQHandler)
GM_UNUSED_VECTOR(RTC_WKUP_IRQHandler)
GM_UNUSED_VECTOR(FLASH_IRQHandler)
GM_UNUSED_VECTOR(RCC_IRQHandler)
GM_UNUSED_VECTOR(DMA1_Stream0_IRQHandler)
GM_UNUSED_VECTOR(DMA1_Stream1_IRQHandler)
GM_UNUSED_VECTOR(DMA1_Stream2_IRQHandler)
GM_UNUSED_VECTOR(DMA1_Stream3_IRQHandler)
GM_UNUSED_VECTOR(DMA1_Stream4_IRQHandler)
GM_UNUSED_VECTOR(DMA1_Stream5_IRQHandler)
GM_UNUSED_VECTOR(DMA1_Stream6_IRQHandler)
GM_UNUSED_VECTOR(ADC_IRQHandler)
GM_UNUSED_VECTOR(SPI1_IRQHandler)
GM_UNUSED_VECTOR(SPI2_IRQHandler)
GM_UNUSED_VECTOR(RTC_Alarm_IRQHandler)
GM_UNUSED_VECTOR(DMA1_Stream7_IRQHandler)
GM_UNUSED_VECTOR(SDIO_IRQHandler)
GM_UNUSED_VECTOR(SPI3_IRQHandler)
GM_UNUSED_VECTOR(DMA2_Stream0_IRQHandler)
GM_UNUSED_VECTOR(DMA2_Stream1_IRQHandler)
GM_UNUSED_VECTOR(DMA2_Stream2_IRQHandler)
GM_UNUSED_VECTOR(DMA2_Stream3_IRQHandler)
GM_UNUSED_VECTOR(DMA2_Stream4_IRQHandler)
GM_UNUSED_VECTOR(DMA2_Stream5_IRQHandler)
GM_UNUSED_VECTOR(DMA2_Stream6_IRQHandler)
GM_UNUSED_VECTOR(DMA2_Stream7_IRQHandler)
GM_UNUSED_VECTOR(FPU_IRQHandler)
GM_UNUSED_VECTOR(SPI4_IRQHandler)
GM_UNUSED_VECTOR(SPI5_IRQHandler)

// FreeRTOS hooks, enabled in ports/stm32/stm32_compat/src/STM32FreeRTOSConfig.h. The stack-overflow hook runs in the context
// switch, on the main stack, and keeps the overflowing task's name (read only if it lies in RAM).
extern "C" void vApplicationStackOverflowHook(TaskHandle_t, char *name) {
    __disable_irq();
    driveOutputsOff();
    gm_fault_traps_stop();
    gm_fault_reason = GM_FAULT_STACK_OVERFLOW;
    pm::Stop stop = baseStop(GM_FAULT_STACK_OVERFLOW);
    stop.pc = returnAddress(__builtin_return_address(0));
    if (pm::within(reinterpret_cast<uintptr_t>(name), 8, ramLow(), ramHigh()))
        pm::packName(name, stop.name0, stop.name1);
    recordAndSpin(stop);
}
extern "C" void vApplicationMallocFailedHook(void) { gm_failsafe_stop(GM_FAULT_MALLOC); }

// newlib's abort() calls _exit(), and assert(), std::terminate and a pure virtual call end in abort(). The core's weak
// _exit() loops with the outputs as they were.
extern "C" [[noreturn]] void _exit(int) { gm_failsafe_stop(GM_FAULT_EXIT); }

#endif // GM_PLATFORM_STM32
