*** Comments ***
T-37 (firmware-update.md 13.18): the module's follow-up after an install must not keep a waiting bootloader in its update mode.
The bootloader restarts its 30 s give-up at every request on the OTA channel, INFO included (boot_update.cpp), so a module
that asks INFO every second kept it waiting for the follow-up's 5 minutes. The module now sends ABORT when the bootloader
answers INFO and holds a slot it can start, and otherwise asks nothing for 40 s at a time (followUpStep() in
lib/NanoPbComm/src/uart/UartOtaSlots.h). j1.py stands in for the module: these tests check what the real bootloader does with
those requests, not the module's code, which the host tests cover (test_uart_ota_slots, test_boot_receiver). The INFO test
is followup_info.robot, a file of its own so that its 40 s in the update mode run beside these.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Test Cases ***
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
