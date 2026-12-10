*** Comments ***
T-77: the controller stops a heater that runs hard while the boiler's reading does not rise (HeaterRiseGuard.h, faults-and-watchdog.md
section 15). The plant without mains is the cleanest way to show it on the real firmware: the heater pin goes on, nothing
heats, and the MAX31855 keeps reading the room, as a thermocouple off the boiler would. plant.robot's heat-up test is the
other half: with mains the boiler warms and the check stays quiet. Plausible numbers, not calibrated ones: "sim-tested" is
not "verified on the machine".

The owner shelved the check on 2026-12-09 (T-95, D-T95-1): no build sets GM_HEATER_RISE_TRIP, so the real image does not
trip. The first test pins that down on the real image. The second is the trip test as it was; it is skipped until a build
sets the flag, and then the Skip line comes out and the first test goes, since it asserts the off state.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETPOINT}         93


*** Test Cases ***
The Heater Rise Check Is Off In The Shipped Image
    [Documentation]    The same plant as below, without mains: the reading stays at the room's temperature and the PID holds
    ...    100 %. The image says once that the check is off, and 40 s later (the trip would have come after 30 s) there is no
    ...    trip, no shutdown, no error for the module, and the heater is still on. This documents the gap the owner accepted
    ...    for now (R-T95-1): with the check off, only the boiler's thermal fuse stops this heater.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    gpioPortA.plant MainsHz 0
    Execute Command    module_start ${SETPOINT}
    # keep=true: the log tester drops the lines before a match, and the note comes with the first loop pass, which may be
    # before or after the link comes up.
    Wait For Log Entry    Heater rise check is off in this build    timeout=15    keep=true
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    plant: heater on    timeout=10
    Should Not Be In Log    Heater runaway    timeout=40    pauseEmulation=true
    Should Not Be In Log    Thermal runaway detected!    timeout=1    pauseEmulation=true
    Should Not Be In Log    plant: heater off    timeout=1    pauseEmulation=true

The Heater Stops When The Boiler Does Not Warm
    [Documentation]    Skipped while the check is shelved (T-95). No mains, so the heater output warms nothing and the
    ...    reading stays at the room's temperature. With a 93 C setpoint the PID holds 100 %, and 30 s later the check ends
    ...    in the over-temperature's own shutdown: the heater goes off, the module hears error 4, and nothing comes on again.
    [Tags]    shelved
    Skip    The heater rise check is shelved and off in every build (T-95, D-T95-1)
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
