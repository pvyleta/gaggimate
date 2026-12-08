*** Comments ***
SQ-07 stage 4a: the first BlackPill sim test. Run it with scripts/sim.sh stm32 test, which builds the two images, writes
the machine set-up (sim-stm32/run.sh --setup-only: platform, sensor models, images, log hooks) and passes its path in as
SETUP. The log hooks copy every gm_log line into Renode's log, where the log tester sees it.
Timeouts are virtual time (Renode's LogTester), so the result does not depend on how busy the PC is.


*** Variables ***
${SETUP}                        ${EMPTY}


*** Test Cases ***
Boots The Real Images And Stops On Link Loss
    [Documentation]    The real bootloader starts slot A, the boot check passes on the two sensor models, and with no
    ...    module on J1 the controller turns the heater and pump off once 20 s pass without a ping.
    Should Not Be Empty    ${SETUP}    Start this with scripts/sim.sh stm32 test, which sets SETUP
    Execute Command    include @${SETUP}
    Create Log Tester    10
    Start Emulation

    Wait For Log Entry    == slot A Reset_Handler    timeout=1
    Wait For Log Entry    (hardware verified)
    Wait For Log Entry    Initialization done    pauseEmulation=true

    # The check counts whole seconds since the last ping ((now - lastPingTime) / 1000 > 20), so it must stay quiet for
    # the first 20 s and trip within the next few. Stage 3 saw it 21.0 s after "Initialization done". With
    # pauseEmulation, the log tester pauses the emulation when its timeout runs out, so the 20 s are exact.
    Should Not Be In Log    Ping timeout detected    timeout=20    pauseEmulation=true
    Wait For Log Entry    Ping timeout detected. Turning off heater and pump for safety.    timeout=3
