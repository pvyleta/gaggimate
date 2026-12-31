*** Settings ***
Documentation       What safety, task_stalls, failsafe_entries and runaway.robot share: the module stand-in's setpoint, the
...                 plant's lines for an output coming on, switching the outputs on as the module would, and the checks of
...                 a stop from the test-fault image.
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETPOINT}             93
${ANY_OUTPUT_ON}        plant: (heater on|pump on|valve open|alt on)


*** Keywords ***
Switch On The Outputs
    [Documentation]    Once the controller takes commands (the caller has paused at "Initialization done"), as the module
    ...    would: the boiler setpoint, the valve open, the pump at full power and the alt relay (SSR2, PA8) on. The heater
    ...    comes on when the stand-in sends the gains again, within a second. Leaves the emulation paused with all four
    ...    on. Full power, not half: PSM holds the pump's gate high at every decision then, so only a stop drives it low,
    ...    and a stop that missed PA1 cannot pass by landing where PSM held the gate low anyway (The Pump Had No Pulse
    ...    After The Stop).
    Execute Command    module_setpoint ${SETPOINT}
    Execute Command    module_valve 1
    Execute Command    module_pump 100
    Execute Command    module_alt 1
    # keep=true: the valve, the alt relay and the pump come on in the same few milliseconds, in any order (the pump at
    # PSM's next decision).
    Wait For Log Entry    plant: valve open    timeout=1    keep=true
    Wait For Log Entry    plant: alt on    timeout=1    keep=true
    Wait For Log Entry    plant: pump on    timeout=1    keep=true
    Wait For Log Entry    plant: heater on    timeout=2    pauseEmulation=true

Switch On The Outputs And Set The Fault
    [Documentation]    Starts the test-fault image with the plant and the module stand-in, which switches the heater, the
    ...    valve, the pump and the alt relay on, and sets the kind of fault, which the loop task makes from 10 s after boot.
    ...    Call Set Up The Plant with SETUP_FAULTTEST first, and look up any function address (Function Start) in between:
    ...    this starts the emulation. Leaves it paused with all four outputs on, and the log tester holding only the lines
    ...    after the heater came on.
    [Arguments]    ${kind}
    ${at}=    Execute Command    sysbus GetSymbolAddress "gm_test_fault_kind"
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Execute Command    sysbus WriteDoubleWord ${at.strip()} ${kind}
    Switch On The Outputs

Every Output Went Off At The Stop
    [Documentation]    Pins the fail-safe's driveOutputsOff() (gm_failsafe.cpp) over every entry of GAGGIUINO_V3_OUTPUTS:
    ...    given the line of the fail-safe stop, waited for with keep=true, the first "heater off", "alt off" and "valve
    ...    closed" since the outputs came on (or since the line the caller last waited for without keep) are the stop's,
    ...    the pump has not had one pulse since the stop (The Pump Had No Pulse After The Stop), the watchdog's reset
    ...    follows, and no output came on through the reset. Returns the record the next boot found.
    [Arguments]    ${stop}
    ${heater}=    Wait For Log Entry    plant: heater off    timeout=1    keep=true
    ${alt}=    Wait For Log Entry    plant: alt off    timeout=1    keep=true
    ${valve}=    Wait For Log Entry    plant: valve closed    timeout=1    keep=true
    ${reset}=    Wait For Log Entry    == bootloader Reset_Handler    timeout=3    keep=true
    ${record}=    Wait For Log Entry    ${RECORD}    timeout=1    keep=true
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=1    keep=true
    Should Not Be In Log    ${ANY_OUTPUT_ON}    timeout=0.1    treatAsRegex=true
    ${t_stop}=    Time Of    ${stop}
    ${t_heater}=    Time Of    ${heater}
    ${t_alt}=    Time Of    ${alt}
    ${t_valve}=    Time Of    ${valve}
    ${t_pump}=    Time Of    ${pump}
    Should Be True    0 <= ${t_heater} - ${t_stop} < 0.001    the heater went off at ${t_heater} s, the stop at ${t_stop} s
    Should Be True    0 <= ${t_alt} - ${t_stop} < 0.001    the alt relay went off at ${t_alt} s, the stop at ${t_stop} s
    Should Be True    0 <= ${t_valve} - ${t_stop} < 0.001    the valve closed at ${t_valve} s, the stop at ${t_stop} s
    The Pump Had No Pulse After The Stop    ${t_pump}    ${t_stop}
    The Watchdog Reset The Chip    ${reset}    ${t_stop}
    RETURN    ${record}

The Pump Had No Pulse After The Stop
    [Documentation]    Pins the pump's gate (PA1) at a stop. The pump ran at full power (Switch On The Outputs), and
    ...    `t_stop` is a line logged before the stop drives the outputs and less than 1 ms before an output it drives after
    ...    the pump's gate went off: the valve in driveOutputsOff() (gm_failsafe.cpp), the valve or the alt relay in
    ...    thermalRunawayShutdown(). The plant logged the pump off within the bound below of that line, so the gate's last
    ...    fall came less than 20 ms after it, and not before it. Logs the time to the console, so that each CI run shows
    ...    the margin.
    [Arguments]    ${t_pump}    ${t_stop}
    ${after}=    Evaluate    ${t_pump} - ${t_stop}
    Log To Console    ${TEST NAME}: the pump went off ${after} s after the stop
    # Where 2.499 and 2.52 come from. At full power PSM (range 100, DimmedPump; a decision at every second zero-cross,
    # every 20 ms on the plant's 50 Hz mains) adds 100 to its accumulator at each decision, never skips and writes the
    # gate high each time, so the gate stays high from the pump's first decision until something drives it low. The stop
    # drives PA1 low before the valve (GAGGIUINO_V3_OUTPUTS order in driveOutputsOff(); heater, pump, valve, alt in
    # thermalRunawayShutdown()), which went off 0 to 1 ms after the line, so the gate fell 0 to 1 ms after it.
    # The plant takes the time of the fall and logs the pump off at its first 10 ms step at least 2.5 s later
    # (GaggiPlant.cs, PumpIdleSeconds): 2.5 to 2.511 s after the line, plus the lag of the step's stamp, at most one
    # Renode quantum (100 us by default; run.sh sets none). 2.52 leaves 9 ms over that. A fail-safe stop that missed PA1
    # leaves the gate high until the watchdog's reset, and the plant then logs the pump off about 4.5 s after the line; a
    # gate that falls 20 ms or more after the line (a pulse of PSM's after the stop) fails too. 2.499, not 2.5: the
    # difference of two times printed to 9 decimals.
    Should Be True    2.499 <= ${after} < 2.52    the pump went off at ${t_pump} s, ${after} s after the stop at ${t_stop} s

A Task Stalled With Its Output On Trips The Task Watchdog
    [Documentation]    The test-fault image suspends the task that marks the slot `label` (gm_task_watchdog_logic.h's
    ...    LABELS) while its output is on, and logs the uptime of the suspension once it has seen the output on. Every
    ...    output stays on until the supervisor's stop, which the record puts within the task's timeout (in ms) plus one
    ...    check period (100 ms) of the suspension, and not before the timeout less the task's last pass (`pass_ms`, at
    ...    most the gap between two of its marks). Returns the record.
    [Arguments]    ${kind}    ${label}    ${timeout_ms}    ${pass_ms}=50
    Set Up The Plant    ${SETUP_FAULTTEST}
    Switch On The Outputs And Set The Fault    ${kind}
    # Without keep: every line from here on comes after the suspension, so the first "off" of an output is the stop's
    # only if the output stayed on until then.
    ${suspended}=    Wait For Log Entry    to stall slot ${label}    timeout=4
    ${limit}=    Evaluate    ${timeout_ms} / 1000 + 0.5
    ${stop}=    Wait For Log Entry    == gm_failsafe_stop    timeout=${limit}    keep=true
    ${record}=    Every Output Went Off At The Stop    ${stop}
    Field Should Be    ${record}    REASON    ${STOP_TASK_STALL}
    Field Should Be    ${record}    IPSR    0
    ${at}=    Evaluate    int(re.search(r' at ([0-9]+) ms ', $suspended).group(1))    modules=re
    ${upms}=    Field Of    ${record}    UPMS
    ${after}=    Evaluate    ${upms} - ${at}
    # The task marked at most one of its passes (10 ms for the heater, 17 ms for the pump, 250 ms for the thermocouple)
    # before it was suspended, and the supervisor stops at its first check that finds the mark older than the timeout. Up
    # to 2 ms more: a tick can pass between the check and the stop's read of the uptime, and between the suspension and
    # its read.
    Should Be True    ${timeout_ms} - ${pass_ms} < ${after} <= ${timeout_ms} + 102
    ...    the stop came ${after} ms after the ${label} task was suspended
    RETURN    ${record}

The Watchdog Reset The Chip
    [Documentation]    The reset that ended a stop was the independent watchdog's: 2 s after its last reload, which the
    ...    supervisor makes every 100 ms until the stop, with IWDGRSTF (and PINRSTF, which every reset sets).
    [Arguments]    ${reset}    ${t_stop}
    Should Contain    ${reset}    RCC_CSR=0x24000000
    ${t_reset}=    Time Of    ${reset}
    ${after}=    Evaluate    ${t_reset} - ${t_stop}
    Should Be True    1.85 < ${after} <= 2.05    the watchdog reset the chip ${after} s after the stop
