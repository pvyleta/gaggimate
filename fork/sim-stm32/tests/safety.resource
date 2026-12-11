*** Settings ***
Documentation       What safety.robot, failsafe_entries.robot and runaway.robot share: the module stand-in's setpoint, the
...                 plant's lines for an output coming on, switching the outputs on as the module would, and the checks of
...                 a stop from the test-fault image.
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETPOINT}             93
${ANY_OUTPUT_ON}        plant: (heater on|pump on|valve open|alt on)


*** Keywords ***
Switch On The Outputs
    [Documentation]    Once the controller takes commands (the caller has paused at "Initialization done"), as the module
    ...    would: the boiler setpoint, the valve open, the pump at half power. The heater comes on when the stand-in sends
    ...    the gains again, within a second. Leaves the emulation paused with all three on.
    Execute Command    module_setpoint ${SETPOINT}
    Execute Command    module_valve 1
    Execute Command    module_pump 50
    # keep=true: the valve and the pump come on in the same few milliseconds, in either order.
    Wait For Log Entry    plant: valve open    timeout=1    keep=true
    Wait For Log Entry    plant: pump on    timeout=1    keep=true
    Wait For Log Entry    plant: heater on    timeout=2    pauseEmulation=true

Switch On The Outputs And Set The Fault
    [Documentation]    Starts the test-fault image with the plant and the module stand-in, which switches the heater, the
    ...    valve and the pump on, and sets the kind of fault, which the loop task makes from 10 s after boot. Call Set Up
    ...    The Plant with SETUP_FAULTTEST first, and look up any function address (Function Start) in between: this starts
    ...    the emulation. Leaves it paused with all three outputs on, and the log tester holding only the lines after the
    ...    heater came on.
    [Arguments]    ${kind}
    ${at}=    Execute Command    sysbus GetSymbolAddress "gm_test_fault_kind"
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Execute Command    sysbus WriteDoubleWord ${at.strip()} ${kind}
    Switch On The Outputs

Every Output Went Off At The Stop
    [Documentation]    Given the line of the fail-safe stop, waited for with keep=true: the first "heater off" and "valve
    ...    closed" since the outputs came on (or since the line the caller last waited for without keep) are the stop's,
    ...    the pump has not had one pulse since the stop (the plant logs it off once its gate has stayed low 2.5 s), the
    ...    watchdog's reset follows, and no output came on through the reset. Returns the record the next boot found.
    [Arguments]    ${stop}
    ${heater}=    Wait For Log Entry    plant: heater off    timeout=1    keep=true
    ${valve}=    Wait For Log Entry    plant: valve closed    timeout=1    keep=true
    ${reset}=    Wait For Log Entry    == bootloader Reset_Handler    timeout=3    keep=true
    ${record}=    Wait For Log Entry    ${RECORD}    timeout=1    keep=true
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=1    keep=true
    Should Not Be In Log    ${ANY_OUTPUT_ON}    timeout=0.1    treatAsRegex=true
    ${t_stop}=    Time Of    ${stop}
    ${t_heater}=    Time Of    ${heater}
    ${t_valve}=    Time Of    ${valve}
    ${t_pump}=    Time Of    ${pump}
    Should Be True    0 <= ${t_heater} - ${t_stop} < 0.001    the heater went off at ${t_heater} s, the stop at ${t_stop} s
    Should Be True    0 <= ${t_valve} - ${t_stop} < 0.001    the valve closed at ${t_valve} s, the stop at ${t_stop} s
    Should Be True    2.4 <= ${t_pump} - ${t_stop} < 2.7    the pump went off at ${t_pump} s, the stop at ${t_stop} s
    The Watchdog Reset The Chip    ${reset}    ${t_stop}
    RETURN    ${record}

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
