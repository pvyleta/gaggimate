*** Comments ***
Stage 4d of SQ-07 (#92): the controller's safety paths with the machine around the board.
Each test switches the heater, the valve, the pump and the alt relay on through the module stand-in (module.py), as the
module would, then breaks something and checks, from the plant's lines and the hooks' lines (" t=<seconds>"), that the
controller turns the outputs off within the limits its code sets, that they stay off, and what the module hears. The
tests only watch: no safety path is changed for them. The faults and the stalled tasks come from the test-fault image of slot A
(fault_traps.robot), the open thermocouple and the welded heater relay from the models (fork/sim-stm32/README.md).

Where each safety path of AGENTS.md hard rule 1 is tested in the sim:
- the thermal-runaway stop: a thermocouple that reads open circuit, and a boiler past 170 C, runaway.robot (a file of its
  own so that its long watches run beside these);
- the heater held off until the thermocouple's first valid read: a thermocouple that reads open circuit from power-on,
  runaway.robot;
- the 20 s link-loss stop: boot.robot (no module at all) and plant.robot (outputs on, the alt relay too, then the pings
  stop);
- the pump gate's zero-cross watchdog: zero_cross.robot;
- the fail-safe stop: every output off at a fault, a failed configASSERT and abort(), here, the alt relay (SSR2, PA8)
  and the pump's gate at full power included; each fault trap and the record it leaves, fault_traps.robot;
- the task watchdog: a stalled loop, brew switch, heater (with the heater on) and pump task (with the pump running), here;
  a hung processor, which only the hardware watchdog catches, reset_flags.robot;
- the post-mortem: the record, fault_traps.robot and here; the report that reaches the module after the reset, here;
- the update gate: refused with the heater, the pump alone or the valve alone on, refusals.robot.
Not reached in the sim (no test here would catch them broken; fork/sim-stm32/README.md, "Safety paths"):
- a reading of 0 C or below counting as a failed read (host tests only, test_thermocouple_cutoff);
- the autotune's aborts on a sensor error or above 125 C (no autotune command in module.py, no host test of the abort);
- the HardFault_Handler and BusFault_Handler entries (Renode reads 0 from unmapped memory, and no test fault escalates);
- a stall of the steam switch's task, and a task that never starts (the task watchdog's 15 s start-up budget);
- outputs off at power-on: Renode starts the pins low and the plant counts a reset as every output off.
What the sim cannot reach stays with the machine: the side-quest file's stage 4 wrap-up.

The outputs as the plant logs them: heater, valve and alt as they change; the pump, which PSM pulses at the zero-crosses,
as on, and as off once its gate has stayed low for 2.5 s (GaggiPlant.cs). So a pump logged off 2.5 s after a stop has not
had a single pulse since the stop. The tests run the pump at full power, where PSM never holds the gate low by itself
(safety.resource, The Pump Had No Pulse After The Stop).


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
    [Documentation]    Pins driveOutputsOff() (gm_failsafe.cpp) for all four outputs. With the heater at full power, the
    ...    valve open, the pump at full power and the alt relay on, the controller reads through a null pointer. The
    ...    MemManage handler ends in the fail-safe stop, which masks interrupts and drives the outputs off before it does
    ...    anything else, then spins without reloading the watchdog. The watchdog resets the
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
    ${alt}=    Wait For Log Entry    plant: alt off    timeout=1    keep=true
    ${valve}=    Wait For Log Entry    plant: valve closed    timeout=1    keep=true    pauseEmulation=true
    Execute Command    module_pings 0
    ${reset}=    Wait For Log Entry    == bootloader Reset_Handler    timeout=3    keep=true
    ${record}=    Wait For Log Entry    ${RECORD}    timeout=1    keep=true
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=1    keep=true
    Wait For Log Entry    Initialization done    timeout=10    keep=true
    Should Not Be In Log    ${ANY_OUTPUT_ON}    timeout=5    treatAsRegex=true
    ${t_fault}=    Time Of    ${fault}
    ${t_heater}=    Time Of    ${heater}
    ${t_alt}=    Time Of    ${alt}
    ${t_valve}=    Time Of    ${valve}
    ${t_reset}=    Time Of    ${reset}
    ${t_pump}=    Time Of    ${pump}
    Should Be True    0 <= ${t_heater} - ${t_fault} < 0.001    the heater went off at ${t_heater} s, the fault at ${t_fault} s
    Should Be True    0 <= ${t_alt} - ${t_fault} < 0.001    the alt relay went off at ${t_alt} s, the fault at ${t_fault} s
    Should Be True    0 <= ${t_valve} - ${t_fault} < 0.001    the valve closed at ${t_valve} s, the fault at ${t_fault} s
    The Pump Had No Pulse After The Stop    ${t_pump}    ${t_fault}
    The Watchdog Reset The Chip    ${reset}    ${t_fault}
    Field Should Be    ${record}    REASON    ${STOP_MEMMANAGE}

A Stalled Task Trips The Task Watchdog And The Next Boot Reports It
    [Documentation]    Pins the task watchdog's stop for the loop task, and driveOutputsOff() for all four outputs. With
    ...    the heater at full power, the valve open, the pump at full power and the alt relay on, the loop task blocks for
    ...    good and stops marking itself alive. The heater and pump tasks run on, so the outputs stay on until the task
    ...    watchdog's supervisor finds the loop task's mark more than 2 s old (it checks every 100 ms) and calls the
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
    # The heater was at full power since before the stall, so its first "off" is the stop's.
    Should Be True    0 <= ${t_heater} - ${t_stop} < 0.001    the heater went off at ${t_heater} s, the stop at ${t_stop} s
    Should Be True    0 <= ${t_alt} - ${t_stop} < 0.001    the alt relay went off at ${t_alt} s, the stop at ${t_stop} s
    Should Be True    0 <= ${t_valve} - ${t_stop} < 0.001    the valve closed at ${t_valve} s, the stop at ${t_stop} s
    The Pump Had No Pulse After The Stop    ${t_pump}    ${t_stop}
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
    [Documentation]    T-83: the tasks that read the brew and steam switches are watched too. Pins the task watchdog's
    ...    stop for the brew switch's task, and driveOutputsOff() for all four outputs. With the heater at full power, the
    ...    valve open, the pump at full power and the alt relay on, the brew switch's task is suspended. Its switch drives
    ...    no output, and the loop, heater and pump tasks run on, so the outputs stay on until the supervisor finds that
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
    ...    task's mark more than 2 s old and calls the fail-safe stop: every output off at once (driveOutputsOff(), the
    ...    alt relay and the pump's gate included), the record names the task.
    ${record}=    A Task Stalled With Its Output On Trips The Task Watchdog    ${KIND_HEATER_STALL}    heater    2000
    Field Should Be    ${record}    DETAIL    ${TASK_HEATER}

A Stalled Pump Task Is Stopped With The Pump Running
    [Documentation]    #175: the pump's task sets the pump's power, and the zero-cross interrupt keeps driving the gate at
    ...    that power when the task stops (high at every decision, at the full power used here). It is suspended at a
    ...    moment the gate is on, so the pump runs on until the supervisor finds the pump task's mark more than 1 s old and
    ...    calls the fail-safe stop: every output off at once (driveOutputsOff(), the alt relay included), no pulse after
    ...    it, the record names the task.
    ${record}=    A Task Stalled With Its Output On Trips The Task Watchdog    ${KIND_PUMP_STALL}    pump    1000
    Field Should Be    ${record}    DETAIL    ${TASK_PUMP}

A Failed Assert Turns Every Output Off At Once
    [Documentation]    #175: a kernel call with a null queue handle fails the kernel's own configASSERT. The kernel's C
    ...    files are built with the fork's configASSERT (STM32FreeRTOSConfig.h), which calls the fail-safe stop: every
    ...    output off at once (driveOutputsOff(), the alt relay and the pump's gate included), the record names the reason
    ...    and the kernel function.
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
    ...    fork's _exit() calls the fail-safe stop: every output off at once (driveOutputsOff(), the alt relay and the
    ...    pump's gate included), the record names the reason and _exit().
    Set Up The Plant    ${SETUP_FAULTTEST}
    ${function}=    Function Start    _exit
    Switch On The Outputs And Set The Fault    ${KIND_ABORT}
    ${stop}=    Wait For Log Entry    == gm_failsafe_stop    timeout=4    keep=true
    ${record}=    Every Output Went Off At The Stop    ${stop}
    Field Should Be    ${record}    REASON    ${STOP_EXIT}
    Field Should Be    ${record}    IPSR    0
    PC Should Be In    ${record}    ${function}    _exit
