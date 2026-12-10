*** Comments ***
The slow part of plant.robot: a cold boiler heated to the setpoint and held there, more than two minutes of virtual time.
Tagged `slow`, so pull-request CI and `fork/scripts/sim.sh stm32 test` leave it out; the nightly CI run, `--slow` and the
checks before a release run it (README.md). The plant and the module stand-in are as in plant.robot.


*** Settings ***
Resource            ${CURDIR}/common.resource
Test Tags           slow


*** Variables ***
${SETPOINT}         93


*** Test Cases ***
The Boiler Heats To The Setpoint And Holds It
    [Documentation]    The stand-in brings J1 up and sends the display's default gains and a 93 C setpoint. The controller
    ...    heats at full power, eases off as the boiler nears the setpoint, overshoots a little, as the machine does
    ...    (LEDGER L-167: 3 C with the tuned gains), and then cycles the heater to hold it. The controller's own reports
    ...    over J1 follow the plant's boiler.
    Set Up The Plant
    Execute Command    module_start ${SETPOINT}
    # The link comes up about a second before the controller takes commands, so the setpoint that turns the heater on is
    # the one the stand-in sends again 5 s after the link came up, as the module does (module.py).
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    j1 module: sent gains    timeout=1
    Wait For Log Entry    Initialization done    timeout=2
    ${on}=    Wait For Log Entry    plant: heater on    timeout=6
    ${from}=    Time Of    ${on}

    # Full power: about 1.4 C/s, so 68 C of rise takes about a minute, the last degrees slower as the controller eases off.
    ${reached}=    Set Variable    ${None}
    FOR    ${i}    IN RANGE    24
        ${t}    ${boiler}    ${heater}=    Next Plant Summary
        IF    ${boiler} >= ${SETPOINT} - 0.5
            ${reached}=    Set Variable    ${t}
            BREAK
        END
    END
    Should Not Be Equal    ${reached}    ${None}    the boiler did not reach ${SETPOINT} C within two minutes
    ${took}=    Evaluate    ${reached} - ${from}
    Should Be True    40 < ${took} < 100    the boiler took ${took} s to reach the setpoint

    # Held for the next minute: never more than 3 C over or 1 C under, the heater cycling at part power.
    ${peak}=    Set Variable    ${boiler}
    FOR    ${i}    IN RANGE    12
        ${t}    ${boiler}    ${heater}=    Next Plant Summary
        Should Be True    ${SETPOINT} - 1 <= ${boiler} <= ${SETPOINT} + 3    boiler ${boiler} C at ${t} s
        ${peak}=    Evaluate    max(${peak}, ${boiler})
    END
    Should Be True    0 < ${heater} < 30    the heater ran ${heater} % over the last 5 s
    Log    peak ${peak} C; at ${t} s the boiler is at ${boiler} C with the heater at ${heater} %

    ${report}=    Wait For Log Entry    j1 module: controller reports    timeout=6
    ${reported}=    Evaluate    float(re.search(r'controller reports ([0-9.]+) C', $report).group(1))    modules=re
    Should Be True    abs(${reported} - ${boiler}) < 1.0    the controller reports ${reported} C, the plant has ${boiler} C
