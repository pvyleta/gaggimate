// SQ-02 bootloader: the vector table. In C, because C++ would treat the stack address below as a dynamic initializer, and
// nothing runs those here. Only the 16 Cortex-M4 system entries: the bootloader enables no interrupt.
#include <stdint.h>

extern uint32_t _estack;
void Reset_Handler(void);
void Fault_Handler(void);

__attribute__((section(".isr_vector"), used)) void (*const g_bootloader_vectors[16])(void) = {
    (void (*)(void))&_estack, // initial stack pointer
    Reset_Handler,
    Fault_Handler, // NMI
    Fault_Handler, // HardFault
    Fault_Handler, // MemManage
    Fault_Handler, // BusFault
    Fault_Handler, // UsageFault
    0,
    0,
    0,
    0,
    Fault_Handler, // SVCall
    Fault_Handler, // DebugMonitor
    0,
    Fault_Handler, // PendSV
    Fault_Handler, // SysTick
};
