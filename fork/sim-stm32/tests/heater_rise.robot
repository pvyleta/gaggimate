*** Comments ***
T-77, #352: the controller stops a heater that runs hard while the boiler's reading does not rise (HeaterRiseGuard.h, faults-and-watchdog.md
section 7). The plant without mains is the cleanest way to show it on the real firmware: the heater pin goes on, nothing
heats, and the MAX31855 keeps reading the room, as a thermocouple off the boiler would. plant.robot's heat-up test is the
other half: with mains the boiler warms and the check stays quiet. Plausible numbers, not calibrated ones: "sim-tested" is
not "verified on the machine".

The window is 45 s without a step response from the autotune, and follows from one when the module sends it with the heater
gains (HeaterRiseGuard.h windowMsFor()); the second test sends the one the machine's autotune measured (L-167).


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETPOINT}         93


*** Test Cases ***
The Heater Stops When The Boiler Does Not Warm
    [Documentation]    No mains, so the heater output warms nothing and the reading stays at the room's temperature. With
    ...    a 93 C setpoint the PID holds 100 %, and with no step response from an autotune, 45 s later the check stops every
    ...    output: the heater goes off, the module hears error 65, and nothing comes on again.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    gpioPortA.plant MainsHz 0
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    j1 module: link up    timeout=10
    ${on}=    Wait For Log Entry    plant: heater on    timeout=10
    ${from}=    Time Of    ${on}

    # The log tester drops lines before a match, so wait in the order they come: the check's line, the pin (the outputs
    # stop before the stop's line is printed), then the stop's line.
    ${trip}=    Wait For Log Entry    Heater runaway: output 100% for 45.0 s    timeout=50
    ${off}=    Wait For Log Entry    plant: heater off    timeout=1
    Wait For Log Entry    Boiler not heating: heater, pump and valve off until a restart    timeout=1
    Wait For Log Entry    j1 module: controller error 65 (boiler not heating)    timeout=4
    ${t_off}=    Time Of    ${off}
    ${t_trip}=    Time Of    ${trip}
    ${ran}=    Evaluate    ${t_off} - ${from}
    # The guard sees the full output at the loop task's next pass (about every 250 ms) and trips 45 s after that.
    Should Be True    44.9 < ${ran} < 46.5    the heater ran ${ran} s at full power before the stop
    Should Be True    0 <= ${t_off} - ${t_trip} < 0.1    the heater went off at ${t_off} s, the trip logged at ${t_trip} s

    # Latched: the stand-in keeps sending the setpoint and pinging, and the heater stays off.
    Should Not Be In Log    plant: heater on    timeout=15    pauseEmulation=true

The Autotune's Step Response Sets The Window
    [Documentation]    The stand-in sends the step response the machine's autotune measured (9 s dead time, 4.6 s lag,
    ...    1.48 C/s) with the gains before it asks for heat: the window is 1.3 x 9 + 2 x 4.6 = 20.9 s, and the check stops
    ...    the heater that long after it goes to full.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    gpioPortA.plant MainsHz 0
    Execute Command    module_start 0
    Wait For Log Entry    j1 module: link up    timeout=10
    Execute Command    module_step 9 4.6 1.48
    Wait For Log Entry    Heater rise window 20.9 s    timeout=5
    Execute Command    module_setpoint ${SETPOINT}
    ${on}=    Wait For Log Entry    plant: heater on    timeout=10
    ${from}=    Time Of    ${on}
    ${trip}=    Wait For Log Entry    Heater runaway: output 100% for 20.9 s    timeout=25
    ${off}=    Wait For Log Entry    plant: heater off    timeout=1
    Wait For Log Entry    j1 module: controller error 65 (boiler not heating)    timeout=4
    ${t_off}=    Time Of    ${off}
    ${ran}=    Evaluate    ${t_off} - ${from}
    Should Be True    20.8 < ${ran} < 22.5    the heater ran ${ran} s at full power before the stop
