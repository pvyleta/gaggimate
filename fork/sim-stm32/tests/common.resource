*** Settings ***
Documentation       What the BlackPill sim tests share (SQ-07 (#92)). fork/scripts/sim.sh stm32
...                 test passes SETUP: the machine set-up that fork/sim-stm32/run.sh --setup-only writes (platform, models,
...                 images, log hooks). Timeouts are virtual time.


*** Variables ***
${SETUP}                    ${EMPTY}
# The same machine with the test-fault slot A image (env:controller-stm32-blackpill-faulttest-a), which fork/scripts/sim.sh
# stm32 test builds.
${SETUP_FAULTTEST}          ${EMPTY}
# RM0383 memory map.
${FLASH}                    0x08000000
${FLASH_SR}                 0x40023C0C
${RCC_CSR}                  0x40023874
${RTC_BKP17R}               0x40002894
${RTC_BKP18R}               0x40002898
${RTC_BKP19R}               0x4000289C
${DMA1_S5CR}                0x40026088
${DMA1_S5NDTR}              0x4002608C
# gm_slots_logic.h: slot A's header at flash offset 0x4000 (sector 1), its flag words, the mode word.
${SLOT_A}                   0x4000
${SLOT_A_SIZE}              0x3C000
${SLOT_A_IMAGE}             0x4200
${H_CONFIRMED}              0x4080
${H_BOOTS_0}                0x4088
${H_BOOTS_1}                0x408C
${MODE_ENTER_UPDATE}        0x54445055
${FLASH_ERRORS}             0x1F2
# J1 request (j1.py): ACTIVATE slot B with an MD5 of zeros. Slot B holds nothing, so the bootloader refuses it (BAD_STATE,
# ActivateReason::NotValid) and waits for the next request, as after T-37's refused ACTIVATE (NoActivationLeft) or a BEGIN
# with no answer.
${ACTIVATE_B}               06 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
# What run.sh's hook at gm_postmortem_boot logs: the record of the last stop, before the new boot counts or clears it.
${RECORD}                   == gm_postmortem_boot (the record of the last stop)
# GM_FAULT_* in gm_failsafe.h: why the controller stopped, the record's REASON.
${STOP_ASSERT}              1
${STOP_MALLOC}              2
${STOP_STACK_OVERFLOW}      3
${STOP_USAGE}               6
${STOP_MEMMANAGE}           7
${STOP_NMI}                 8
${STOP_ERROR_HANDLER}       9
${STOP_EXIT}                10
${STOP_TASK_STALL}          11
${STOP_UNUSED_VECTOR}       12


*** Keywords ***
Set Up The BlackPill
    [Documentation]    The machine as stm32 run builds it, the J1 helper (j1.py) and a log tester; not started yet. With
    ...    `setup`, another machine set-up that run.sh wrote: SETUP_FAULTTEST has the test-fault image in slot A.
    [Arguments]    ${setup}=${SETUP}
    Should Not Be Empty    ${setup}    Start this with fork/scripts/sim.sh stm32 test, which sets SETUP and SETUP_FAULTTEST
    Load The Machine    ${setup}
    Execute Command    include @${CURDIR}/j1.py
    Create Log Tester    10

Load The Machine
    [Documentation]    Includes a machine set-up that run.sh wrote and lets the emulation run ahead of real time. By default
    ...    Renode slows the emulation down to real time whenever the PC could go faster, as it can in the bootloader and in
    ...    the controller's first seconds. The tests count virtual time only (their timeouts, module.py, the plant), so
    ...    nothing here waits on the wall clock.
    [Arguments]    ${setup}
    Execute Command    include @${setup}
    Execute Command    emulation SetGlobalAdvanceImmediately true

Set Up The Plant
    [Documentation]    The BlackPill and its plant, with the module stand-in (module.py) loaded but not started.
    [Arguments]    ${setup}=${SETUP}
    Set Up The BlackPill    ${setup}
    Execute Command    include @${CURDIR}/module.py

Next Plant Summary
    [Documentation]    The plant's next five-second summary: its virtual time, the boiler in C and the heater's share in %.
    ${line}=    Wait For Log Entry    plant: boiler    timeout=6
    ${t}=    Time Of    ${line}
    ${m}=    Evaluate    re.search(r'plant: boiler ([0-9.]+) C, heater (\\d+) %', $line)    modules=re
    ${boiler}=    Evaluate    float($m.group(1))
    ${heater}=    Evaluate    int($m.group(2))
    RETURN    ${t}    ${boiler}    ${heater}

Ask For The Update Mode
    [Documentation]    As the application does before its reset into the bootloader: BKP17R = MODE_ENTER_UPDATE.
    Execute Command    sysbus WriteDoubleWord ${RTC_BKP17R} ${MODE_ENTER_UPDATE}

Leave No Valid Slot
    [Documentation]    Slot A's header zeroed, written as the ST-Link would write it: no slot can start, so the bootloader
    ...    waits in its update mode with no time limit.
    Execute Command    flash_controller Fill ${SLOT_A} 0x200 0

Wait For The Update Mode
    [Documentation]    Until the bootloader is in its update mode and listening on J1. runUpdate() starts the crystal,
    ...    SysTick, USART2 and its DMA ring first; bytes sent before that are lost, as on the chip.
    Wait For Log Entry    == bootloader update mode    timeout=1    pauseEmulation=true
    Execute Command    emulation RunFor "0.01"

Time Of
    [Documentation]    The virtual time, in seconds, at which a hook logged a line: run.sh ends each one with " t=<seconds>".
    ...    Take times and values from such lines, not from reads after a pause: the log tester pauses at the end of a
    ...    quantum, or not at all when the line was already logged, and the firmware may have moved on by then.
    [Arguments]    ${line}
    ${t}=    Evaluate    float(re.search(r' t=([0-9.]+)\s*$', $line).group(1))    modules=re
    RETURN    ${t}

Value Of
    [Arguments]    ${command}
    ${out}=    Execute Command    ${command}
    ${value}=    Convert To Integer    ${out.strip()}
    RETURN    ${value}

Word Should Be
    [Arguments]    ${address}    ${expected}
    ${value}=    Value Of    sysbus ReadDoubleWord ${address}
    Should Be Equal As Integers    ${value}    ${expected}    word at ${address}: ${value}, expected ${expected}

Flash Word Should Be
    [Arguments]    ${offset}    ${expected}
    ${address}=    Evaluate    ${FLASH} + ${offset}
    Word Should Be    ${address}    ${expected}

Flash Should Report No Error
    ${sr}=    Value Of    sysbus ReadDoubleWord ${FLASH_SR}
    ${errors}=    Evaluate    ${sr} & ${FLASH_ERRORS}
    Should Be Equal As Integers    ${errors}    0    FLASH_SR 0x${sr}: error flags set

Clocks Should Be
    [Documentation]    HCLK as the RCC model works it out, and what follows it: SysTick, the DWT, the CPU's rate.
    [Arguments]    ${hz}
    ${hclk}=    Value Of    rcc HClock
    Should Be Equal As Integers    ${hclk}    ${hz}    HCLK
    ${systick}=    Value Of    nvic Frequency
    Should Be Equal As Integers    ${systick}    ${hz}    SysTick
    ${dwt}=    Value Of    dwt Frequency
    Should Be Equal As Integers    ${dwt}    ${hz}    DWT
    ${mips}=    Value Of    cpu PerformanceInMips
    ${want}=    Evaluate    ${hz} // 1000000
    Should Be Equal As Integers    ${mips}    ${want}    CPU MIPS

Send On J1 And Expect
    [Documentation]    Runs a j1.py command that sends a request and prints the answer the board gives on success; waits
    ...    for that answer on J1.
    [Arguments]    ${command}    ${timeout}=3
    ${answer}=    Execute Command    ${command}
    Wait For Bytes On Uart    ${answer.strip()}    timeout=${timeout}

Send On J1 And Expect Answer
    [Documentation]    Sends a request with a j1.py command and waits for a given answer: command, status, value.
    [Arguments]    ${command}    ${cmd}    ${status}    ${value}    ${timeout}=3
    Execute Command    ${command}
    ${answer}=    Execute Command    j1_answer ${cmd} ${status} ${value}
    Wait For Bytes On Uart    ${answer.strip()}    timeout=${timeout}

Field Of
    [Documentation]    The value of NAME=0x... in a line that a run.sh hook logged.
    [Arguments]    ${line}    ${name}
    ${value}=    Evaluate    int(re.search(r' ${name}=0x([0-9A-Fa-f]+)', $line).group(1), 16)    modules=re
    RETURN    ${value}

Field Should Be
    [Arguments]    ${line}    ${name}    ${expected}
    ${value}=    Field Of    ${line}    ${name}
    Should Be Equal As Integers    ${value}    ${expected}    ${name} in: ${line}

Function Start
    [Documentation]    Where a function of the loaded images starts in flash. Look it up before the emulation starts: after
    ...    the chip's reset Renode finds no symbols. Of the addresses filed under the name, the one in flash: Renode files a
    ...    function's static variables under the function's name too.
    [Arguments]    ${name}
    ${all}=    Execute Command    sysbus GetAllSymbolAddresses "${name}"
    ${start}=    Evaluate
    ...    min(a for a in (int(h, 16) for h in re.findall(r'0x[0-9A-Fa-f]+', $all)) if 0x08000000 <= a < 0x08080000) & ~1
    ...    modules=re
    RETURN    ${start}

PC Should Be In
    [Documentation]    The record's PC lies in the function that starts at `start` (Function Start), within its first 512
    ...    bytes.
    [Arguments]    ${record}    ${start}    ${name}
    ${pc}=    Field Of    ${record}    PC
    Should Be True    ${start} <= ${pc} < ${start} + 512    the record's PC ${pc} is not in ${name} (${start}): ${record}

Bits Should Be Set
    [Arguments]    ${line}    ${name}    ${bits}
    ${value}=    Field Of    ${line}    ${name}
    ${set}=    Evaluate    ${value} & ${bits}
    Should Be Equal As Integers    ${set}    ${bits}    ${name} lacks ${bits} in: ${line}
