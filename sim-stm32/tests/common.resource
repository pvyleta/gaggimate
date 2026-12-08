*** Settings ***
Documentation       What the BlackPill sim tests share (side-quests/SQ-07-simulate-the-machine.md). scripts/sim.sh stm32
...                 test passes SETUP: the machine set-up that sim-stm32/run.sh --setup-only writes (platform, models,
...                 images, log hooks). Timeouts are virtual time.


*** Variables ***
${SETUP}                    ${EMPTY}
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


*** Keywords ***
Set Up The BlackPill
    [Documentation]    The machine as stm32 run builds it, the J1 helper (j1.py) and a log tester; not started yet.
    Should Not Be Empty    ${SETUP}    Start this with scripts/sim.sh stm32 test, which sets SETUP
    Execute Command    include @${SETUP}
    Execute Command    include @${CURDIR}/j1.py
    Create Log Tester    10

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
