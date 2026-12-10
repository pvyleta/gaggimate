*** Comments ***
The INFO half of followup.robot (T-37, firmware-update.md 13.18): a follow-up that asks INFO every second keeps a waiting
bootloader in its update mode, and its ABORT ends the wait. A file of its own because it spends 40 s of virtual time in
the update mode, where the bootloader polls its registers and the sim runs slowest, and the files run in parallel.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Test Cases ***
INFO Keeps A Waiting Bootloader Until The Follow-Up's ABORT
    [Documentation]    The application's request sends the bootloader into its update mode with slot A valid, and the module's
    ...    ACTIVATE is refused. INFO every second, as the follow-up asked before T-37, keeps it there past 30 s: 40 s later
    ...    it still answers as the bootloader. The ABORT the follow-up sends now ends the wait at once: the bootloader
    ...    answers OK, resets 100 ms later and starts slot A.
    Set Up The BlackPill
    Ask For The Update Mode
    Create Terminal Tester    sysbus.usart2    binaryMode=true    defaultPauseEmulation=true
    ${update}=    Wait For Log Entry    == bootloader update mode    timeout=1    pauseEmulation=true
    Execute Command    emulation RunFor "0.01"
    Send On J1 And Expect Answer    j1_request "${ACTIVATE_B}"    6    1    2
    FOR    ${i}    IN RANGE    40
        Execute Command    emulation RunFor "1"
        Send On J1 And Expect    j1_info 1    timeout=1
    END
    Send On J1 And Expect Answer    j1_request "04"    4    0    0    timeout=1
    ${reset}=    Wait For Log Entry    == bootloader Reset_Handler    timeout=1    pauseEmulation=true
    ${from}=    Time Of    ${update}
    ${to}=    Time Of    ${reset}
    ${after}=    Evaluate    ${to} - ${from}
    Should Be True    40.0 < ${after} < 41.5    the bootloader left ${after} s after its update mode started
    Wait For Log Entry    == slot A Reset_Handler    timeout=1    pauseEmulation=true
