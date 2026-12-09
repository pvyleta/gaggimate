*** Comments ***
The fault traps (STM32-PORT.md section 14): a null-pointer read, an integer division by zero, a stack overflow into a guard
and a call into RAM must each fault through its own vector and end in the fail-safe stop, and the next boot must find a
post-mortem record that names the fault. scripts/sim.sh stm32 test builds a test-fault image of slot A (-DGM_STM32_TEST_FAULT,
fault 10 s after boot) in a build folder of its own and passes its machine set-up in as SETUP_FAULTTEST. One image covers every
kind: each test writes the kind into gm_test_fault_kind before the fault time. A normal image (SETUP) must run without any
trap.

The values come from the hook at gm_postmortem_boot (sim-stm32/run.sh), which logs the record's words as the last stop left
them, before the new boot counts or clears it. Renode models the Cortex-M MPU, CCR.DIV_0_TRP and the stacking faults, but
not MPU_CTRL.HFNMIENA (its MPU stays on in HardFault); the stop turns the MPU off before it reads memory, so that makes no
difference here. Renode answers a read of unmapped memory with 0 instead of a bus error, so the bus-error fault (1) is left
to the bench.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETUP_FAULTTEST}          ${EMPTY}
# GM_FAULT_* in gm_failsafe.h.
${STOP_USAGE}               6
${STOP_MEMMANAGE}           7
# CFSR bits (ARMv7-M): IACCVIOL, DACCVIOL, MMARVALID, DIVBYZERO.
${IACCVIOL}                 0x00000001
${DACCVIOL_MMARVALID}       0x00000082
${DIVBYZERO}                0x02000000
# Task names as the record packs them: the first characters, little-endian.
${NAME_LOOP}                0x706F6F6C
${NAME_MSP}                 0x0070736D
${RECORD}                   == gm_postmortem_boot (the record of the last stop)


*** Test Cases ***
A Normal Build Runs Without A Trap
    [Documentation]    The traps are on from early in setup() and the task guard moves at every switch. A minute of the
    ...    normal image (boot check, link-loss stop, every task running) must not stop the controller.
    Set Up The BlackPill
    ${record}=    Wait For Log Entry    ${RECORD}    timeout=1
    Should Contain    ${record}    REASON=0x00000000
    # keep=true: these two waits leave the lines before their match in the log tester, so that a fault or a reset before
    # them still fails the check below.
    Wait For Log Entry    Initialization done    timeout=15    keep=true
    Wait For Log Entry    Ping timeout detected. Turning off heater and pump for safety.    timeout=25    keep=true
    Should Not Be In Log    == (HardFault|MemManage|BusFault|UsageFault)_Handler|== gm_failsafe_stop|== bootloader Reset_Handler
    ...    timeout=35    treatAsRegex=true

A Null-Pointer Read Faults Through MemManage
    ${record}=    Fault On Purpose    3    MemManage_Handler    pc_in=gm_test_fault_poll
    Field Should Be    ${record}    REASON    ${STOP_MEMMANAGE}
    Field Should Be    ${record}    IPSR    4
    Bits Should Be Set    ${record}    CFSR    ${DACCVIOL_MMARVALID}
    Field Should Be    ${record}    MMFAR    0

A 32-Bit Division By Zero Faults Through UsageFault
    ${record}=    Fault On Purpose    4    UsageFault_Handler    pc_in=gm_test_fault_poll
    Field Should Be    ${record}    REASON    ${STOP_USAGE}
    Field Should Be    ${record}    IPSR    6
    Bits Should Be Set    ${record}    CFSR    ${DIVBYZERO}

A 64-Bit Division By Zero Faults Through UsageFault
    [Documentation]    The run-time library's 64-bit division calls __aeabi_ldiv0 for a zero divisor, which divides by
    ...    zero in hardware.
    ${record}=    Fault On Purpose    8    UsageFault_Handler    pc_in=__aeabi_ldiv0
    Field Should Be    ${record}    REASON    ${STOP_USAGE}
    Bits Should Be Set    ${record}    CFSR    ${DIVBYZERO}

A Task Stack Overflow Hits The Task Guard
    [Documentation]    The loop task recurses until a write reaches the guard at the low end of its stack; the record
    ...    names the task.
    ${record}=    Fault On Purpose    5    MemManage_Handler
    Field Should Be    ${record}    REASON    ${STOP_MEMMANAGE}
    Bits Should Be Set    ${record}    CFSR    ${DACCVIOL_MMARVALID}
    Field Should Be    ${record}    NAME0    ${NAME_LOOP}

A Main Stack Overflow Hits The Main Stack Guard
    [Documentation]    The loop task moves to the main stack and recurses there until a write reaches the guard at its
    ...    bottom. The handler pushes nothing before it moves to a stack of its own, so it stops whether or not the exception
    ...    could push its frame; the record names the main stack.
    ${record}=    Fault On Purpose    7    MemManage_Handler
    Field Should Be    ${record}    REASON    ${STOP_MEMMANAGE}
    Bits Should Be Set    ${record}    CFSR    ${DACCVIOL_MMARVALID}
    Field Should Be    ${record}    NAME0    ${NAME_MSP}

A Call Into RAM Faults Through MemManage
    ${record}=    Fault On Purpose    6    MemManage_Handler
    Field Should Be    ${record}    REASON    ${STOP_MEMMANAGE}
    Bits Should Be Set    ${record}    CFSR    ${IACCVIOL}
    ${pc}=    Field Of    ${record}    PC
    Should Be True    0x20000000 <= ${pc} < 0x20020000    the stacked PC 0x${pc} is not the call's target in RAM


*** Keywords ***
Fault On Purpose
    [Documentation]    Boots the test-fault image, sets the kind of fault once the controller is up (the loop task makes it
    ...    10 s after boot), waits for its handler and for the record the next boot finds. With `pc_in`, the record's
    ...    stacked PC must lie in that function. Symbols are looked up before the emulation starts (after the chip's reset
    ...    Renode found none of them), and of a function's addresses the one in flash: Renode files a function's static
    ...    variables under the function's name too.
    [Arguments]    ${kind}    ${handler}    ${pc_in}=${EMPTY}
    Should Not Be Empty    ${SETUP_FAULTTEST}
    ...    Start this with scripts/sim.sh stm32 test, which builds the test-fault image and sets SETUP_FAULTTEST
    Execute Command    include @${SETUP_FAULTTEST}
    ${at}=    Execute Command    sysbus GetSymbolAddress "gm_test_fault_kind"
    IF    $pc_in
        ${all}=    Execute Command    sysbus GetAllSymbolAddresses "${pc_in}"
        ${start}=    Evaluate
        ...    min(a for a in (int(h, 16) for h in re.findall(r'0x[0-9A-Fa-f]+', $all)) if 0x08000000 <= a < 0x08080000) & ~1
        ...    modules=re
    END
    Create Log Tester    15
    Wait For Log Entry    Initialization done    pauseEmulation=true
    Execute Command    sysbus WriteDoubleWord ${at.strip()} ${kind}
    Wait For Log Entry    test-fault build: fault
    Wait For Log Entry    == ${handler}
    # The stop spins without reloading the watchdog, which resets the chip within 4 s.
    Wait For Log Entry    == bootloader Reset_Handler    timeout=5
    ${record}=    Wait For Log Entry    ${RECORD}    timeout=1
    IF    $pc_in
        ${pc}=    Field Of    ${record}    PC
        Should Be True    ${start} <= ${pc} < ${start} + 512    the stacked PC ${pc} is not in ${pc_in} (${start}): ${record}
    END
    RETURN    ${record}

Field Of
    [Arguments]    ${line}    ${name}
    ${value}=    Evaluate    int(re.search(r' ${name}=0x([0-9A-Fa-f]+)', $line).group(1), 16)    modules=re
    RETURN    ${value}

Field Should Be
    [Arguments]    ${line}    ${name}    ${expected}
    ${value}=    Field Of    ${line}    ${name}
    Should Be Equal As Integers    ${value}    ${expected}    ${name} in: ${line}

Bits Should Be Set
    [Arguments]    ${line}    ${name}    ${bits}
    ${value}=    Field Of    ${line}    ${name}
    ${set}=    Evaluate    ${value} & ${bits}
    Should Be Equal As Integers    ${set}    ${bits}    ${name} lacks ${bits} in: ${line}
