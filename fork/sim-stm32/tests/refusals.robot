*** Comments ***
T-76 (firmware-update.md 8.2 and 8.5): what the module does after the controller refuses an update now rests on two things
the real firmware does, checked here with j1.py in the module's place. The module's own code (busyRetryDelayMs() and
activateStep() in fork/lib/gm_j1/src/UartOtaSlots.h, ControllerSlots.cpp) is covered by the host tests
(test_uart_ota_slots, test_boot_receiver).
1. A controller that refuses BEGIN as busy, because the module before kept it heating and the new one sends nothing (a
   protocol mismatch), is idle after its link-loss stop, and the module's tries 5, 15 and 35 s after the first refusal
   reach it then.
2. After refusing ACTIVATE because the slot has no activation pair left, the bootloader still waits and takes a BEGIN at
   once, which the module's fallback sends. The fallback writes the same slot again; this sim has only the slot A image,
   so slot A cannot be made the free slot, and that part is checked on the receiver in test_boot_receiver.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETPOINT}         93
# gm_slots_logic.h: slot A's activation pairs, H_ACTIVATIONS (word 48) to word 63.
${H_ACTIVATIONS}    0x40C0


*** Test Cases ***
A Busy Refusal Is Taken After The Link-Loss Stop
    [Documentation]    The stand-in brings the heater on, then stops pinging and sending commands, as a module with
    ...    another protocol version does. BEGIN at the module's pace (busyRetryDelayMs(): the first try, then 5, 15 and
    ...    35 s after it): the first three are refused as busy (BAD_STATE, BusyReason::Busy) while the heater runs. The
    ...    link-loss stop turns everything off, and the next BEGIN sends the application into the bootloader, which answers
    ...    the module's retransmit.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    plant: heater on    timeout=6    pauseEmulation=true
    Execute Command    module_pings 0
    ${quiet}=    Wait For Log Entry    j1 module: pings and commands stop    timeout=1
    ${from}=    Time Of    ${quiet}
    Create Terminal Tester    sysbus.usart2    binaryMode=true    defaultPauseEmulation=true

    Execute Command    emulation RunFor "1"
    Send On J1 And Expect Answer    j1_begin $slot    1    1    1    timeout=1
    Wait For Log Entry    Update request 0x01 refused: the machine is not idle    timeout=1    pauseEmulation=true
    Execute Command    emulation RunFor "5"
    Send On J1 And Expect Answer    j1_begin $slot    1    1    1    timeout=1
    Execute Command    emulation RunFor "10"
    Send On J1 And Expect Answer    j1_begin $slot    1    1    1    timeout=1

    ${stop}=    Wait For Log Entry    Ping timeout detected. Turning off heater and pump for safety.    timeout=10
    ...    pauseEmulation=true
    ${t_stop}=    Time Of    ${stop}
    ${waited}=    Evaluate    ${t_stop} - ${from}
    Should Be True    16 < ${waited} < 23.5    the stop came ${waited} s after the pings stopped
    # The fourth try, 35 s after the first refusal.
    ${rest}=    Evaluate    ${from} + 36 - ${t_stop}
    Log To Console    the stop came ${waited} s after the pings stopped; the fourth try ${rest} s after the stop
    Execute Command    emulation RunFor "${rest}"
    Execute Command    j1_begin $slot
    ${update}=    Wait For Log Entry    == bootloader update mode    timeout=2    pauseEmulation=true
    Execute Command    emulation RunFor "0.01"
    # The module's retransmit; the bootloader answers it.
    Send On J1 And Expect Answer    j1_begin $slot    1    0    0    timeout=1

A Spent Slot's Refusal Leaves The Bootloader Waiting For The Transfer
    [Documentation]    Slot A holds the image, confirmed (as slot.bin is written), with all 8 activation pairs used, as after
    ...    the module went back to this build eight times. In the update mode, ACTIVATE of slot A is refused with
    ...    ActivateReason::NoActivationLeft (6). The bootloader still waits (it answers INFO as the bootloader, free slot B) and
    ...    takes a BEGIN at once, without a reset in between.
    Set Up The BlackPill
    FOR    ${pair}    IN RANGE    8
        ${seq}=    Evaluate    2 + ${pair}
        ${check}=    Evaluate    0xFFFFFFFF ^ ${seq}
        ${at}=    Evaluate    ${H_ACTIVATIONS} + 8 * ${pair}
        ${at2}=    Evaluate    ${at} + 4
        Execute Command    flash_controller Fill ${at} 4 ${seq}
        Execute Command    flash_controller Fill ${at2} 4 ${check}
    END
    Ask For The Update Mode
    Create Terminal Tester    sysbus.usart2    binaryMode=true    defaultPauseEmulation=true
    ${update}=    Wait For Log Entry    == bootloader update mode    timeout=1    pauseEmulation=true
    Execute Command    emulation RunFor "0.01"
    Send On J1 And Expect Answer    j1_activate $slot 0    6    1    6    timeout=1
    # A bootloader that had left would have started slot A, whose application answers INFO differently (who = 0).
    Execute Command    emulation RunFor "0.5"
    Send On J1 And Expect    j1_info 1    timeout=1
    Execute Command    emulation RunFor "0.5"
    Send On J1 And Expect    j1_begin $slot    timeout=1
