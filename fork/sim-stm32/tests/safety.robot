*** Comments ***
Stage 4d of SQ-07 (#92): the controller's safety paths with the machine around the board.
Each test switches the heater, the valve and the pump on through the module stand-in (module.py), as the module would,
then breaks something and checks, from the plant's lines and the hooks' lines (" t=<seconds>"), that the controller
turns the outputs off within the limits its code sets, that they stay off, and what the module hears. The tests only
watch: no safety path is changed for them. The faults and the stalled tasks come from the test-fault image of slot A
(fault_traps.robot), the open thermocouple and the welded heater relay from the models (fork/sim-stm32/README.md).

Where each safety path of AGENTS.md hard rule 1 is tested in the sim:
- the thermal-runaway stop: a thermocouple that reads open circuit, and a boiler past 170 C, runaway.robot (a file of its
  own so that its long watches run beside these);
- the 20 s link-loss stop: boot.robot (no module at all) and plant.robot (outputs on, then the pings stop);
- the fail-safe stop: every output off at a fault, a failed configASSERT and abort(), here; each fault trap and the record
  it leaves, fault_traps.robot;
- the task watchdog: a stalled loop, brew switch, heater (with the heater on) and pump task (with the pump running), here;
  a hung processor, which only the hardware watchdog catches, reset_flags.robot;
- the post-mortem: the record, fault_traps.robot and here; the report that reaches the module after the reset, here.
What the sim cannot reach stays with the machine: the side-quest file's stage 4 wrap-up.

The outputs as the plant logs them: heater, valve and alt as they change; the pump, which PSM pulses at the zero-crosses,
as on, and as off once its gate has stayed low for 2.5 s (GaggiPlant.cs). So a pump logged off 2.5 s after a stop has not
had a single pulse since the stop.


*** Settings ***
Resource            ${CURDIR}/common.resource
Resource            ${CURDIR}/safety.resource


*** Variables ***
# gm_test_fault_kind in the test-fault image (fork/stm32/test_fault/gm_test_fault.cpp): 2 the loop task stops marking itself alive, 3 a
# null-pointer read. The image faults 10 s after boot.
${KIND_TASK_STALL}      2
${KIND_NULL_READ}       3
# 9: the brew switch's task is suspended and stops marking itself alive (T-83).
${KIND_SWITCH_STALL}    9
# 10: the heater's task is suspended while the heater is on; 11: the pump's task while the pump's gate is on; 12: a failed
# configASSERT in the kernel; 13: abort().
${KIND_HEATER_STALL}    10
${KIND_PUMP_STALL}      11
${KIND_ASSERT}          12
${KIND_ABORT}           13
# task_watchdog::Task (gm_task_watchdog_logic.h): the record's DETAIL after a stall.
${TASK_LOOP}            0
${TASK_HEATER}          1
${TASK_PUMP}            4
${TASK_BREW_SWITCH}     5


*** Test Cases ***
A Fault Turns Every Output Off At Once
    [Documentation]    With the heater at full power, the valve open and the pump at half power, the controller reads
    ...    through a null pointer. The MemManage handler ends in the fail-safe stop, which masks interrupts and drives the
    ...    outputs off before it does anything else, then spins without reloading the watchdog. The watchdog resets the
    ...    chip after its 2 s, and the controller boots with every output off. From the stop on, the stand-in sends nothing
    ...    but keepalives, so that anything that comes on would be the controller's own doing: nothing does, through the
    ...    reset and for 5 s after the next "Initialization done".
    Set Up The Plant    ${SETUP_FAULTTEST}
    ${at}=    Execute Command    sysbus GetSymbolAddress "gm_test_fault_kind"
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Execute Command    sysbus WriteDoubleWord ${at.strip()} ${KIND_NULL_READ}
    Switch On The Outputs
    ${fault}=    Wait For Log Entry    == MemManage_Handler    timeout=4
    # keep=true from here: the check at the end looks at every line since the fault, an output that came back on
    # between these lines included.
    ${heater}=    Wait For Log Entry    plant: heater off    timeout=1    keep=true
    ${valve}=    Wait For Log Entry    plant: valve closed    timeout=1    keep=true    pauseEmulation=true
    Execute Command    module_pings 0
    ${reset}=    Wait For Log Entry    == bootloader Reset_Handler    timeout=3    keep=true
    ${record}=    Wait For Log Entry    ${RECORD}    timeout=1    keep=true
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=1    keep=true
    Wait For Log Entry    Initialization done    timeout=10    keep=true
    Should Not Be In Log    ${ANY_OUTPUT_ON}    timeout=5    treatAsRegex=true
    ${t_fault}=    Time Of    ${fault}
    ${t_heater}=    Time Of    ${heater}
    ${t_valve}=    Time Of    ${valve}
    ${t_reset}=    Time Of    ${reset}
    ${t_pump}=    Time Of    ${pump}
    Should Be True    0 <= ${t_heater} - ${t_fault} < 0.001    the heater went off at ${t_heater} s, the fault at ${t_fault} s
    Should Be True    0 <= ${t_valve} - ${t_fault} < 0.001    the valve closed at ${t_valve} s, the fault at ${t_fault} s
    Should Be True    2.4 <= ${t_pump} - ${t_fault} < 2.7    the pump went off at ${t_pump} s, the fault at ${t_fault} s
    The Watchdog Reset The Chip    ${reset}    ${t_fault}
    Field Should Be    ${record}    REASON    ${STOP_MEMMANAGE}

A Stalled Task Trips The Task Watchdog And The Next Boot Reports It
    [Documentation]    With the heater at full power, the valve open and the pump at half power, the loop task blocks
    ...    for good and stops marking itself alive. The heater and pump tasks run on, so the outputs stay on until the
    ...    task watchdog's supervisor finds the loop task's mark more than 2 s old (it checks every 100 ms) and calls the
    ...    fail-safe stop: outputs off, then the record, then no more watchdog reloads. After the watchdog's reset the
    ...    next boot reports the stop to the module over J1, as the module's controller log shows it (the stand-in
    ...    subscribes to that log as the module does).
    Set Up The Plant    ${SETUP_FAULTTEST}
    ${at}=    Execute Command    sysbus GetSymbolAddress "gm_test_fault_kind"
    Execute Command    module_start ${SETPOINT}
    Execute Command    module_log 1
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Execute Command    sysbus WriteDoubleWord ${at.strip()} ${KIND_TASK_STALL}
    Switch On The Outputs
    ${stop}=    Wait For Log Entry    == gm_failsafe_stop    timeout=6
    # keep=true until the check below, which looks at every line from the stop through the reset; after that the
    # stand-in sends its state again and the outputs come back on, as they would with the module.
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
    # The heater was at full power since before the stall, so its first "off" is the stop's.
    Should Be True    0 <= ${t_heater} - ${t_stop} < 0.001    the heater went off at ${t_heater} s, the stop at ${t_stop} s
    Should Be True    0 <= ${t_valve} - ${t_stop} < 0.001    the valve closed at ${t_valve} s, the stop at ${t_stop} s
    Should Be True    2.4 <= ${t_pump} - ${t_stop} < 2.7    the pump went off at ${t_pump} s, the stop at ${t_stop} s
    The Watchdog Reset The Chip    ${reset}    ${t_stop}
    Field Should Be    ${record}    REASON    ${STOP_TASK_STALL}
    Field Should Be    ${record}    DETAIL    ${TASK_LOOP}
    Field Should Be    ${record}    IPSR    0
    # The loop task blocks at its first pass from 10 s of uptime on, and a pass takes about 250 ms; the supervisor stops
    # within 2 s plus one check (100 ms) of its last mark.
    ${upms}=    Field Of    ${record}    UPMS
    Should Be True    12000 < ${upms} < 12400    the stop came at ${upms} ms of uptime

    # The report, as the module receives it once the link is back and it has subscribed again.
    ${cause}=    Wait For Log Entry    j1 module: controller log: \\[[0-9]+\\]\\[I\\]\\[boot\\] reset=    timeout=12
    ...    treatAsRegex=true
    ${line}=    Wait For Log Entry    j1 module: controller log: \\[[0-9]+\\]\\[E\\]\\[boot\\] stop=    timeout=1
    ...    treatAsRegex=true
    Should Contain    ${cause}    reset=iwdg,pin csr=0x24000000
    Should Contain    ${line}    stop=task-stall code=11 count=1 boots=1 upms=${upms} ipsr=0 task=loop at=0x

A Stalled Switch Task Trips The Task Watchdog
    [Documentation]    T-83: the tasks that read the brew and steam switches are watched too. With the heater at full
    ...    power, the valve open and the pump at half power, the brew switch's task is suspended. Its switch drives no
    ...    output, and the loop, heater and pump tasks run on, so the outputs stay on until the supervisor finds that
    ...    task's mark more than 2 s old and calls the fail-safe stop: outputs off at once, the record names the task.
    Set Up The Plant    ${SETUP_FAULTTEST}
    ${at}=    Execute Command    sysbus GetSymbolAddress "gm_test_fault_kind"
    Execute Command    module_start ${SETPOINT}
    Execute Command    module_log 1
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Execute Command    sysbus WriteDoubleWord ${at.strip()} ${KIND_SWITCH_STALL}
    Switch On The Outputs
    ${stop}=    Wait For Log Entry    == gm_failsafe_stop    timeout=6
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
    Field Should Be    ${record}    REASON    ${STOP_TASK_STALL}
    Field Should Be    ${record}    DETAIL    ${TASK_BREW_SWITCH}
    Field Should Be    ${record}    IPSR    0
    # The loop suspends the task at its first pass from 10 s of uptime on; the task marked at most 100 ms before, and the
    # supervisor stops within 2 s plus one check (100 ms) of that mark.
    ${upms}=    Field Of    ${record}    UPMS
    Should Be True    11800 < ${upms} < 12400    the stop came at ${upms} ms of uptime
    ${line}=    Wait For Log Entry    j1 module: controller log: \\[[0-9]+\\]\\[E\\]\\[boot\\] stop=    timeout=13
    ...    treatAsRegex=true
    Should Contain    ${line}    stop=task-stall code=11 count=1 boots=1 upms=${upms} ipsr=0 task=brew at=0x

A Stalled Heater Task Is Stopped With The Heater On
    [Documentation]    #175: the heater's own task switches the heater. It is suspended at a moment the heater is on, so
    ...    the heater stays on while the loop, the pump and every other task run on, until the supervisor finds the heater
    ...    task's mark more than 2 s old and calls the fail-safe stop: every output off at once, the record names the task.
    ${record}=    A Task Stalled With Its Output On Trips The Task Watchdog    ${KIND_HEATER_STALL}    heater    2000
    Field Should Be    ${record}    DETAIL    ${TASK_HEATER}

A Stalled Pump Task Is Stopped With The Pump Running
    [Documentation]    #175: the pump's task sets the pump's power, and the zero-cross interrupt keeps pulsing the gate at
    ...    that power when the task stops. It is suspended at a moment the gate is on, so the pump runs on until the
    ...    supervisor finds the pump task's mark more than 1 s old and calls the fail-safe stop: every output off at once,
    ...    no pulse after it, the record names the task.
    ${record}=    A Task Stalled With Its Output On Trips The Task Watchdog    ${KIND_PUMP_STALL}    pump    1000
    Field Should Be    ${record}    DETAIL    ${TASK_PUMP}

A Failed Assert Turns Every Output Off At Once
    [Documentation]    #175: a kernel call with a null queue handle fails the kernel's own configASSERT. The kernel's C
    ...    files are built with the fork's configASSERT (STM32FreeRTOSConfig.h), which calls the fail-safe stop: every
    ...    output off at once, the record names the reason and the kernel function.
    Set Up The Plant    ${SETUP_FAULTTEST}
    ${function}=    Function Start    uxQueueMessagesWaiting
    Switch On The Outputs And Set The Fault    ${KIND_ASSERT}
    ${stop}=    Wait For Log Entry    == gm_failsafe_stop    timeout=4    keep=true
    ${record}=    Every Output Went Off At The Stop    ${stop}
    Field Should Be    ${record}    REASON    ${STOP_ASSERT}
    Field Should Be    ${record}    IPSR    0
    PC Should Be In    ${record}    ${function}    uxQueueMessagesWaiting

An Abort Turns Every Output Off At Once
    [Documentation]    #175: newlib's abort() ends in _exit(), as assert(), std::terminate and a pure virtual call do. The
    ...    fork's _exit() calls the fail-safe stop: every output off at once, the record names the reason and _exit().
    Set Up The Plant    ${SETUP_FAULTTEST}
    ${function}=    Function Start    _exit
    Switch On The Outputs And Set The Fault    ${KIND_ABORT}
    ${stop}=    Wait For Log Entry    == gm_failsafe_stop    timeout=4    keep=true
    ${record}=    Every Output Went Off At The Stop    ${stop}
    Field Should Be    ${record}    REASON    ${STOP_EXIT}
    Field Should Be    ${record}    IPSR    0
    PC Should Be In    ${record}    ${function}    _exit


*** Keywords ***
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
    ...    check period (100 ms) of the suspension, and not before the timeout less the task's last pass. Returns the
    ...    record.
    [Arguments]    ${kind}    ${label}    ${timeout_ms}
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
    # The task marked at most one of its passes (10 ms for the heater, 17 ms for the pump) before it was suspended, and
    # the supervisor stops at its first check that finds the mark older than the timeout. Up to 2 ms more: a tick can pass
    # between the check and the stop's read of the uptime, and between the suspension and its read.
    Should Be True    ${timeout_ms} - 50 < ${after} <= ${timeout_ms} + 102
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
