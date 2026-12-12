*** Comments ***
T-77: the controller stops a heater that runs hard while the boiler's reading does not rise (HeaterRiseGuard.h, faults-and-watchdog.md
section 7). The plant without mains is the cleanest way to show it on the real firmware: the heater pin goes on, nothing
heats, and the MAX31855 keeps reading the room, as a thermocouple off the boiler would. plant.robot's heat-up test is the
other half: with mains the boiler warms and the check stays quiet. Plausible numbers, not calibrated ones: "sim-tested" is
not "verified on the machine".

The check was shelved from 2026-12-09 (T-95) and is on again since ADR 43 (#351).


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETPOINT}         93


*** Test Cases ***
The Heater Stops When The Boiler Does Not Warm
    [Documentation]    No mains, so the heater output warms nothing and the reading stays at the room's temperature. With
    ...    a 93 C setpoint the PID holds 100 %, and 30 s later the check ends in the over-temperature's own shutdown: the heater goes off, the module hears error 4, and nothing comes on again.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    gpioPortA.plant MainsHz 0
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    j1 module: link up    timeout=10
    ${on}=    Wait For Log Entry    plant: heater on    timeout=10
    ${from}=    Time Of    ${on}

    # The log tester drops lines before a match, so wait in the order they come: the check's line, the shutdown's, then
    # the pin.
    ${trip}=    Wait For Log Entry    Heater runaway: output 100% for 30 s    timeout=35
    Wait For Log Entry    Thermal runaway detected!    timeout=1
    ${off}=    Wait For Log Entry    plant: heater off    timeout=1
    Wait For Log Entry    j1 module: controller error 4 (thermal runaway)    timeout=4
    ${t_off}=    Time Of    ${off}
    ${t_trip}=    Time Of    ${trip}
    ${ran}=    Evaluate    ${t_off} - ${from}
    # The guard sees the full output at the loop task's next pass (about every 250 ms) and trips 30 s after that.
    Should Be True    29.9 < ${ran} < 31.5    the heater ran ${ran} s at full power before the stop
    Should Be True    0 <= ${t_off} - ${t_trip} < 0.1    the heater went off at ${t_off} s, the trip logged at ${t_trip} s

    # Latched: the stand-in keeps sending the setpoint and pinging, and the heater stays off.
    Should Not Be In Log    plant: heater on    timeout=15    pauseEmulation=true
