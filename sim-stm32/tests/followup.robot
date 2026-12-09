*** Comments ***
T-37 (STM32-PORT.md 13.18): the module's follow-up after an install must not keep a waiting bootloader in its update mode.
The bootloader restarts its 30 s give-up at every request on the OTA channel, INFO included (boot_update.cpp), so a module
that asks INFO every second kept it waiting for the follow-up's 5 minutes. The module now sends ABORT when the bootloader
answers INFO and holds a slot it can start, and otherwise asks nothing for 40 s at a time (followUpStep() in
lib/NanoPbComm/src/uart/UartOtaSlots.h). j1.py stands in for the module: these tests check what the real bootloader does with
those requests, not the module's code, which the host tests cover (test_uart_ota_slots, test_boot_receiver).


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
# ACTIVATE slot B with an MD5 of zeros. Slot B holds nothing, so the bootloader refuses it (BAD_STATE, REASON_NOT_VALID) and
# waits for the next request, as after T-37's refused ACTIVATE (REASON_NO_ACTIVATION_LEFT) or a BEGIN with no answer.
${ACTIVATE_B}       06 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00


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

Without INFO The Wait Ends 30 s After The Last Request
    [Documentation]    The fallback when an ABORT cannot end the wait: the follow-up asks nothing for 40 s, longer than the
    ...    give-up. One INFO 10 s after the refused ACTIVATE restarts the 30 s, so the bootloader resets 40 s after its update
    ...    mode started, and slot A starts.
    Set Up The BlackPill
    Ask For The Update Mode
    Create Terminal Tester    sysbus.usart2    binaryMode=true    defaultPauseEmulation=true
    ${update}=    Wait For Log Entry    == bootloader update mode    timeout=1    pauseEmulation=true
    Execute Command    emulation RunFor "0.01"
    Send On J1 And Expect Answer    j1_request "${ACTIVATE_B}"    6    1    2
    Execute Command    emulation RunFor "10"
    Send On J1 And Expect    j1_info 1    timeout=1
    ${reset}=    Wait For Log Entry    == bootloader Reset_Handler    timeout=31    pauseEmulation=true
    ${from}=    Time Of    ${update}
    ${to}=    Time Of    ${reset}
    ${after}=    Evaluate    ${to} - ${from}
    Should Be True    40.0 <= ${after} < 40.3    the bootloader left ${after} s after its update mode started
    Wait For Log Entry    == slot A Reset_Handler    timeout=1    pauseEmulation=true

With No Slot To Start An ABORT Only Resets Into The Same Wait
    [Documentation]    Why the follow-up sends no ABORT to a bootloader with no valid slot: it answers OK, resets, finds
    ...    nothing to start and waits again. The module's check at start sends it the slot A build (13.17).
    Set Up The BlackPill
    Leave No Valid Slot
    Create Terminal Tester    sysbus.usart2    binaryMode=true    defaultPauseEmulation=true
    Wait For The Update Mode
    Send On J1 And Expect    j1_info 0    timeout=1
    Send On J1 And Expect Answer    j1_request "04"    4    0    0    timeout=1
    Wait For Log Entry    == bootloader Reset_Handler    timeout=1    pauseEmulation=true
    Wait For The Update Mode
    Send On J1 And Expect    j1_info 0    timeout=1
