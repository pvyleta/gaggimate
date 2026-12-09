*** Comments ***
Stage 4d of fork/docs/side-quests/SQ-07-simulate-the-machine.md: the controller's safety paths with the machine around the board.
Each test switches the heater, the valve and the pump on through the module stand-in (module.py), as the module would,
then breaks something and checks, from the plant's lines and the hooks' lines (" t=<seconds>"), that the controller
turns the outputs off within the limits its code sets, that they stay off, and what the module hears. The tests only
watch: no safety path is changed for them. The fault and the stalled task come from the test-fault image of slot A
(fault_traps.robot), the open thermocouple and the welded heater relay from the models (fork/sim-stm32/README.md).

Where each safety path of AGENTS.md hard rule 1 is tested in the sim:
- the thermal-runaway stop: a thermocouple that reads open circuit, and a boiler past 170 C, here;
- the 20 s link-loss stop: boot.robot (no module at all) and plant.robot (outputs on, then the pings stop);
- the fail-safe stop: every output off at a fault, here; each fault trap and the record it leaves, fault_traps.robot;
- the task watchdog: a stalled task, here; a hung processor, which only the hardware watchdog catches, reset_flags.robot;
- the post-mortem: the record, fault_traps.robot and here; the report that reaches the module after the reset, here.
What the sim cannot reach stays with the machine: the side-quest file's stage 4 wrap-up.

The outputs as the plant logs them: heater, valve and alt as they change; the pump, which PSM pulses at the zero-crosses,
as on, and as off once its gate has stayed low for 2.5 s (GaggiPlant.cs). So a pump logged off 2.5 s after a stop has not
had a single pulse since the stop.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETPOINT}             93
# gm_test_fault_kind in the test-fault image (gm_postmortem.cpp): 2 the loop task stops marking itself alive, 3 a
# null-pointer read. The image faults 10 s after boot.
${KIND_TASK_STALL}      2
${KIND_NULL_READ}       3
# 9: the brew switch's task is suspended and stops marking itself alive (T-83).
${KIND_SWITCH_STALL}    9
# task_watchdog::TASK_LOOP and TASK_BREW_SWITCH (gm_task_watchdog_logic.h): the record's DETAIL after a stall.
${TASK_LOOP}            0
${TASK_BREW_SWITCH}     5
${ANY_OUTPUT_ON}        plant: (heater on|pump on|valve open|alt on)


*** Test Cases ***
A Thermocouple Reading Open Circuit Trips The Runaway Stop
    [Documentation]    With the heater at full power, the valve open and the pump at half power, the thermocouple reads
    ...    open circuit, as when a wire comes off. Max31855Thermocouple reads it every 250 ms and carries on while fewer
    ...    than 10 of its last 20 reads failed: the 10th failed read puts it in error, and the heater task turns the heater
    ...    off at its next pass. The pass after that, 250 ms later, calls the thermal-runaway stop, which turns off the pump
    ...    and the valve and tells the module (error 4).
    Set Up The Plant
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Switch On The Outputs
    Execute Command    gpioPortA.max31855 Fault 1
    ${first}=    Wait For Log Entry    Failed to read temperature: 1    timeout=1
    ${heater}=    Wait For Log Entry    plant: heater off    timeout=3
    Wait For Log Entry    Thermocouple failure! Error Count: 10,    timeout=1
    ${trip}=    Wait For Log Entry    Thermal runaway detected!    timeout=1
    ${valve}=    Wait For Log Entry    plant: valve closed    timeout=1
    Wait For Log Entry    j1 module: controller error 4 (thermal runaway)    timeout=1
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=3    pauseEmulation=true
    ${t_first}=    Time Of    ${first}
    ${t_heater}=    Time Of    ${heater}
    ${t_trip}=    Time Of    ${trip}
    ${t_valve}=    Time Of    ${valve}
    ${t_pump}=    Time Of    ${pump}
    # Nine more failed reads, 250 ms apart, then the heater task's next pass (every 10 ms). The heater was at full power,
    # so its first "off" is this one.
    ${after}=    Evaluate    ${t_heater} - ${t_first}
    Should Be True    2.24 <= ${after} < 2.27    the heater went off ${after} s after the first failed read
    ${after}=    Evaluate    ${t_trip} - ${t_first}
    Should Be True    2.49 <= ${after} < 2.52    the runaway stop came ${after} s after the first failed read
    Should Be True    0 <= ${t_valve} - ${t_trip} < 0.001    the valve closed at ${t_valve} s, the stop at ${t_trip} s
    Should Be True    2.4 <= ${t_pump} - ${t_trip} < 2.7    the pump went off at ${t_pump} s, the stop at ${t_trip} s
    Execute Command    gpioPortA.max31855 Fault 0
    The Runaway Stop Holds

A Boiler Past 170 C Trips The Runaway Stop
    [Documentation]    The heater's solid-state relay welds shut: the boiler heats at full power whatever the controller
    ...    drives (the plant's HeaterStuckOn). To save time it starts at 160 C, so the controller keeps its own heater
    ...    output off (the boiler is far above the 93 C setpoint); the pump runs at half power against the closed valve.
    ...    Once the thermocouple's filtered reading passes MAX_SAFE_TEMP, 170 C, the next read calls the thermal-runaway
    ...    stop: the pump goes off and the module is told (error 4). No software reaches past a welded relay: the boiler
    ...    goes on heating.
    Set Up The Plant
    Execute Command    gpioPortA.plant BoilerC 160
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Execute Command    module_pump 50
    Wait For Log Entry    plant: pump on    timeout=1    pauseEmulation=true
    Execute Command    gpioPortA.plant HeaterStuckOn true
    Wait For Log Entry    plant: heater SSR stuck on    timeout=1
    # About 1.3 C/s from just under 160 C, and the filter's lag of about a second.
    ${failure}=    Wait For Log Entry    Thermocouple failure!    timeout=20
    ${trip}=    Wait For Log Entry    Thermal runaway detected!    timeout=1
    Wait For Log Entry    j1 module: controller error 4 (thermal runaway)    timeout=1
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=3
    Should Contain    ${failure}    Error Count: 0,
    ${reading}=    Evaluate    float(re.search(r'Temperature: ([0-9.]+)', $failure).group(1))    modules=re
    # The filter moves a fifth of the way to each new read, about 0.3 C a read here: the first reading over 170 C.
    Should Be True    170 < ${reading} < 170.5    the controller stopped at a reading of ${reading} C
    ${t_trip}=    Time Of    ${trip}
    ${t_pump}=    Time Of    ${pump}
    Should Be True    2.4 <= ${t_pump} - ${t_trip} < 2.7    the pump went off at ${t_pump} s, the stop at ${t_trip} s
    # The whole summary after the stop: the heater output off all the time, the pump off, the boiler still climbing.
    Wait For Log Entry    plant: boiler    timeout=6
    ${t1}    ${boiler1}    ${heater1}=    Next Plant Summary
    ${t2}    ${boiler2}    ${heater2}=    Next Plant Summary
    Should Be True    ${heater1} == ${heater2} == 0    the heater output was on for ${heater1} % and ${heater2} % of 5 s
    Should Be True    170 < ${boiler1} < ${boiler2}    the boiler was at ${boiler1} C at ${t1} s and ${boiler2} C at ${t2} s
    Execute Command    gpioPortA.plant HeaterStuckOn false
    Execute Command    gpioPortA.plant BoilerC 90
    The Runaway Stop Holds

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

The Runaway Stop Holds
    [Documentation]    The thermal-runaway stop lasts until the controller restarts. With the cause gone and the
    ...    stand-in sending its whole state again (setpoint, valve open, pump at half power), as the module does when it
    ...    resumes, nothing comes on for 15 s, and the thermocouple task goes on reporting the failure.
    Execute Command    module_pings 0
    Execute Command    module_pings 1
    Wait For Log Entry    j1 module: pings and commands resume    timeout=1
    Should Not Be In Log    ${ANY_OUTPUT_ON}    timeout=15    treatAsRegex=true
    Wait For Log Entry    Thermocouple failure!    timeout=1

The Watchdog Reset The Chip
    [Documentation]    The reset that ended a stop was the independent watchdog's: 2 s after its last reload, which the
    ...    supervisor makes every 100 ms until the stop, with IWDGRSTF (and PINRSTF, which every reset sets).
    [Arguments]    ${reset}    ${t_stop}
    Should Contain    ${reset}    RCC_CSR=0x24000000
    ${t_reset}=    Time Of    ${reset}
    ${after}=    Evaluate    ${t_reset} - ${t_stop}
    Should Be True    1.85 < ${after} <= 2.05    the watchdog reset the chip ${after} s after the stop
