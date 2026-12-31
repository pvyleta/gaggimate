*** Comments ***
#280: the fail-safe's entries that safety.robot does not reach, and the two watched tasks task_stalls.robot does not stall. Each test
switches the heater, the valve, the pump (at full power) and the alt relay on through the module stand-in, as
safety.robot's do, sets a kind of the test-fault image of slot A (fork/stm32/test_fault/gm_test_fault.cpp), and checks
that every output goes off at the stop, which pins driveOutputsOff() (gm_failsafe.cpp) for all four outputs, that none
comes on through the watchdog's reset, and what the record holds. A file of its own so that it runs beside
safety.robot in CI's shards (weights.txt).


*** Settings ***
Resource            ${CURDIR}/common.resource
Resource            ${CURDIR}/safety.resource


*** Variables ***
# gm_test_fault_kind in the test-fault image.
${KIND_MALLOC}              14
${KIND_UNUSED_VECTOR}       15
${KIND_ERROR_HANDLER}       16
${KIND_NMI}                 17
${KIND_STACK_CHECK}         18
${KIND_TC_STALL}            19
${KIND_ADC_STALL}           20
# IPSR of the unused vector: 16 + FPU_IRQn (81 on the F411); of NMI, 2; of PendSV, where FreeRTOS switches tasks, 14.
${IPSR_FPU_IRQ}             97
${IPSR_NMI}                 2
${IPSR_PENDSV}              14
# "Heat", the first characters of Heater::loop, as the record packs them: little-endian.
${NAME_HEATER}              0x74616548
# task_watchdog::Task (gm_task_watchdog_logic.h).
${TASK_THERMOCOUPLE}        2
${TASK_ADC}                 3


*** Test Cases ***
Running Out Of Heap Turns Every Output Off At Once
    [Documentation]    A malloc() of more than the whole RAM: newlib's _sbrk_r (heap_useNewlib_ST.c) calls the
    ...    malloc-failed hook, which calls the fail-safe stop instead of returning null to code that does not check:
    ...    every output off at once (driveOutputsOff(), the alt relay and the pump's gate included).
    Set Up The Plant    ${SETUP_FAULTTEST}
    Switch On The Outputs And Set The Fault    ${KIND_MALLOC}
    ${stop}=    Wait For Log Entry    == gm_failsafe_stop    timeout=4    keep=true
    ${record}=    Every Output Went Off At The Stop    ${stop}
    Field Should Be    ${record}    REASON    ${STOP_MALLOC}
    Field Should Be    ${record}    IPSR    0

An Unhandled Interrupt Turns Every Output Off At Once
    [Documentation]    An interrupt that nothing in the build handles (the FPU's), enabled and made pending through the
    ...    NVIC. Its vector is gm_unused_vector, not the startup file's Default_Handler loop, which would leave the
    ...    outputs on until the watchdog's reset: every output off at once (driveOutputsOff(), the alt relay and the
    ...    pump's gate included), the record's IPSR names the interrupt.
    Set Up The Plant    ${SETUP_FAULTTEST}
    Switch On The Outputs And Set The Fault    ${KIND_UNUSED_VECTOR}
    ${stop}=    Wait For Log Entry    == gm_unused_vector    timeout=4    keep=true
    ${record}=    Every Output Went Off At The Stop    ${stop}
    Field Should Be    ${record}    REASON    ${STOP_UNUSED_VECTOR}
    Field Should Be    ${record}    IPSR    ${IPSR_FPU_IRQ}

The Core's Error Handler Turns Every Output Off At Once
    [Documentation]    The STM32 core's Error_Handler(), which hal_conf_extra.h sends to the fail-safe stop in place of the
    ...    core's endless loop: every output off at once (driveOutputsOff(), the alt relay and the pump's gate
    ...    included), the record names the reason and the caller.
    Set Up The Plant    ${SETUP_FAULTTEST}
    ${function}=    Function Start    gm_test_fault_error_handler
    Switch On The Outputs And Set The Fault    ${KIND_ERROR_HANDLER}
    ${stop}=    Wait For Log Entry    == gm_failsafe_stop    timeout=4    keep=true
    ${record}=    Every Output Went Off At The Stop    ${stop}
    Field Should Be    ${record}    REASON    ${STOP_ERROR_HANDLER}
    Field Should Be    ${record}    IPSR    0
    PC Should Be In    ${record}    ${function}    gm_test_fault_error_handler

An NMI Turns Every Output Off At Once
    [Documentation]    The non-maskable interrupt, made pending by software (ICSR.NMIPENDSET). Its vector enters the
    ...    fail-safe stop like a fault: every output off at once (driveOutputsOff(), the alt relay and the pump's gate
    ...    included), the record names it.
    Set Up The Plant    ${SETUP_FAULTTEST}
    Switch On The Outputs And Set The Fault    ${KIND_NMI}
    ${stop}=    Wait For Log Entry    == NMI_Handler    timeout=4    keep=true
    ${record}=    Every Output Went Off At The Stop    ${stop}
    Field Should Be    ${record}    REASON    ${STOP_NMI}
    Field Should Be    ${record}    IPSR    ${IPSR_NMI}

A Broken Stack Check Turns Every Output Off At Once
    [Documentation]    FreeRTOS's stack-overflow check (method 2) finds the first 16 bytes of the heater task's stack
    ...    changed at its next switch away. A real overflow of the running task faults on its MPU guard first (the
    ...    guard covers those bytes: fault_traps.robot), so the loop task overwrites them while the heater task waits,
    ...    as a stray write from another task would. The hook, in the context switch, turns every output off at once
    ...    (driveOutputsOff(), the alt relay and the pump's gate included) and the record names the task.
    Set Up The Plant    ${SETUP_FAULTTEST}
    Switch On The Outputs And Set The Fault    ${KIND_STACK_CHECK}
    ${stop}=    Wait For Log Entry    == vApplicationStackOverflowHook    timeout=4    keep=true
    ${record}=    Every Output Went Off At The Stop    ${stop}
    Field Should Be    ${record}    REASON    ${STOP_STACK_OVERFLOW}
    Field Should Be    ${record}    IPSR    ${IPSR_PENDSV}
    Field Should Be    ${record}    NAME0    ${NAME_HEATER}

A Stalled Thermocouple Task Trips The Task Watchdog
    [Documentation]    The thermocouple's task is suspended. The heater's task runs on with the last reading, so the
    ...    heater heats on with nothing watching the boiler, until the supervisor finds the thermocouple task's mark more
    ...    than 1 s old: every output off at once (driveOutputsOff(), the alt relay and the pump's gate included), the
    ...    record names the task.
    ${record}=    A Task Stalled With Its Output On Trips The Task Watchdog    ${KIND_TC_STALL}    tc    1000    250
    Field Should Be    ${record}    DETAIL    ${TASK_THERMOCOUPLE}

A Stalled ADC Task Trips The Task Watchdog
    [Documentation]    The ADC's task is suspended, so the pressure samples stop. The pump runs at a set power here
    ...    (POWER mode), which reads no pressure, so it runs on until the supervisor finds the ADC task's mark more than
    ...    2 s old: every output off at once (driveOutputsOff(), the alt relay and the pump's gate included), the record
    ...    names the task. With a pressure target the stale guard would hold the pump off first (pressure.robot).
    ${record}=    A Task Stalled With Its Output On Trips The Task Watchdog    ${KIND_ADC_STALL}    adc    2000
    Field Should Be    ${record}    DETAIL    ${TASK_ADC}
