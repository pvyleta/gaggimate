*** Comments ***
SQ-07 stage 4a: the first BlackPill sim test. Run it with fork/scripts/sim.sh stm32 test, which builds the two images, writes
the machine set-up (fork/sim-stm32/run.sh --setup-only: platform, sensor models, images, log hooks) and passes its path in as
SETUP. The log hooks copy every gm_log line into Renode's log, where the log tester sees it, stamped with the virtual time.
Timeouts are virtual time (Renode's LogTester), so the result does not depend on how busy the PC is.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Test Cases ***
Boots The Real Images And Stops On Link Loss
    [Documentation]    The real bootloader starts slot A, the boot check passes on the two sensor models, and with no
    ...    module on J1 the controller logs its link-loss stop once 20 s pass without a ping. This test reads only the log
    ...    line; that the heater, valve and pump really go off is plant.robot's check.
    Should Not Be Empty    ${SETUP}    Start this with fork/scripts/sim.sh stm32 test, which sets SETUP
    Load The Machine    ${SETUP}
    Create Log Tester    10
    Start Emulation

    Wait For Log Entry    == slot A Reset_Handler    timeout=1
    Wait For Log Entry    (fixed configuration)
    ${ready}=    Wait For Log Entry    Initialization done

    # The check counts whole seconds since the last ping ((now - lastPingTime) / 1000 > 20), so it must stay quiet for
    # the first 20 s and trip within the next few. Stage 3 saw it 21.0 s after "Initialization done". The two times come
    # from the log lines themselves, so they do not depend on when the test looked.
    ${stop}=    Wait For Log Entry    Ping timeout detected. Turning off heater and pump for safety.    timeout=25
    ${from}=    Time Of    ${ready}
    ${to}=    Time Of    ${stop}
    ${quiet}=    Evaluate    ${to} - ${from}
    Should Be True    20.0 < ${quiet} < 23.0    the link-loss stop came ${quiet} s after "Initialization done"

The Boot That Rejects A Slot Reports It Rejected
    [Documentation]    Slot A is on trial with all ten boot words used, so this boot rejects it, finds no other slot and
    ...    waits for the module. Its INFO must show the rejection it has just written (T-70): slot A valid and rejected
    ...    (flags 0x05), reason "never confirmed" (2), and A as the free slot.
    Set Up The BlackPill
    Execute Command    flash_controller Fill ${H_CONFIRMED} 4 0xFFFFFFFF
    Execute Command    flash_controller Fill ${H_BOOTS_0} 40 0
    Create Terminal Tester    sysbus.usart2    binaryMode=true    defaultPauseEmulation=true
    Wait For The Update Mode
    Send On J1 And Expect    j1_info_slot_a 0 3 5 2 10 0    timeout=1
