*** Comments ***
Stage 4d of SQ-07 (#92): the controller's safety paths with the machine around the board.
Each test switches the heater, the valve, the pump and the alt relay on through the module stand-in (module.py), as the
module would, then breaks something and checks, from the plant's lines and the hooks' lines (" t=<seconds>"), that the
controller turns the outputs off within the limits its code sets, that they stay off, and what the module hears. The
tests only watch: no safety path is changed for them. The faults come from the test-fault image of slot A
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
- the task watchdog: a stalled loop, brew switch, heater (with the heater on) and pump task (with the pump running),
  task_stalls.robot;
  a hung processor, which only the hardware watchdog catches, reset_flags.robot;
- the post-mortem: the record, fault_traps.robot and here; the report that reaches the module after the reset,
  task_stalls.robot;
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
# gm_test_fault_kind in the test-fault image (fork/stm32/test_fault/gm_test_fault.cpp): 3 a null-pointer read. The image
# faults 10 s after boot.
${KIND_NULL_READ}       3
# 12: a failed configASSERT in the kernel; 13: abort().
${KIND_ASSERT}          12
${KIND_ABORT}           13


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
