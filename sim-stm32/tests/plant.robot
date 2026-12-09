*** Comments ***
Stage 4c of side-quests/SQ-07-simulate-the-machine.md: the machine around the board. The plant (models/GaggiPlant.cs)
pulses the zero-cross into PA0, watches the four outputs, heats a boiler that feeds the MAX31855 model and pressurises a
pump circuit that feeds the ADS1015 model; the module stand-in (module.py) keeps J1 up, pings and sends commands, as the
module would. The plant and the stand-in log each event with the virtual time (" t=<seconds>"), and the tests take values
and times from those lines. Plausible numbers, not calibrated ones: "sim-tested" is not "verified on the machine".


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETPOINT}         93


*** Test Cases ***
The Controller Counts 100 Zero-Crosses A Second
    [Documentation]    On 50 Hz mains the plant pulls PA0 low at each of the 100 zero-crosses a second. The pump's start-up
    ...    count (PSM cps() in DimmedPump::setup) sees them through EXTI0 for one second and reports 100 Hz, then divides
    ...    by two, as on the machine (LEDGER L-180).
    Set Up The BlackPill
    ${line}=    Wait For Log Entry    Detected ZC frequency:    timeout=10
    ${hz}=    Evaluate    int(re.search(r'Detected ZC frequency: (\\d+)Hz', $line).group(1))    modules=re
    Should Be True    99 <= ${hz} <= 101    the controller counted ${hz} zero-crosses a second
    Wait For Log Entry    Detected 2 signals per wave, dividing down to    timeout=1
    # The plant's own count over its first five seconds.
    ${summary}=    Wait For Log Entry    plant: boiler    timeout=5
    Should Contain    ${summary}    zero-cross 100 Hz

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

The Outputs Go Off When The Pings Stop
    [Documentation]    With the heater at full power, the valve open and the pump at half power, the stand-in stops
    ...    pinging but keeps the link up, as a module whose application hangs. The controller keeps its outputs for 20 s
    ...    after the last ping, then turns them off (the link-loss stop) and they stay off.
    Set Up The Plant
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    plant: heater on    timeout=6    pauseEmulation=true
    Execute Command    module_valve 1
    Execute Command    module_pump 50
    Wait For Log Entry    plant: valve open    timeout=1
    Wait For Log Entry    plant: pump on    timeout=1    pauseEmulation=true
    Execute Command    module_pings 0
    ${quiet}=    Wait For Log Entry    j1 module: pings and commands stop    timeout=1
    ${from}=    Time Of    ${quiet}

    # The last ping or command went out at most 2 s before; the controller trips 21 to 21.25 s after it. The heater runs
    # at full power until then, so its first "off" is the stop; the times below check that it stayed on long enough.
    ${heater}=    Wait For Log Entry    plant: heater off    timeout=25
    ${valve}=    Wait For Log Entry    plant: valve closed    timeout=1
    ${stop}=    Wait For Log Entry    Ping timeout detected. Turning off heater and pump for safety.    timeout=1
    # The controller mutes the link for 2 s at the stop; once it is back it tells the module, about 2.2 s after the
    # stop, before the plant calls the pump off.
    Wait For Log Entry    j1 module: controller error 5 (ping timeout)    timeout=4
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=2
    ${t_heater}=    Time Of    ${heater}
    ${t_valve}=    Time Of    ${valve}
    ${t_stop}=    Time Of    ${stop}
    ${t_pump}=    Time Of    ${pump}
    ${waited}=    Evaluate    ${t_heater} - ${from}
    Should Be True    19 < ${waited} < 23.5    the heater went off ${waited} s after the pings stopped
    Should Be True    0 <= ${t_stop} - ${t_heater} < 0.1    the heater went off at ${t_heater} s, the stop logged at ${t_stop} s
    Should Be True    0 <= ${t_stop} - ${t_valve} < 0.1    the valve closed at ${t_valve} s, the stop logged at ${t_stop} s
    # The pump counts as off once its gate has stayed low for 2.5 s (GaggiPlant.cs).
    Should Be True    2.4 <= ${t_pump} - ${t_stop} < 2.7    the pump went off at ${t_pump} s

    # Nothing comes on again.
    Should Not Be In Log    plant: heater on    timeout=10    pauseEmulation=true
    # The first summary after the stop still covers the seconds before it; the next one is all after.
    Wait For Log Entry    plant: boiler    timeout=5
    ${summary}=    Wait For Log Entry    plant: boiler    timeout=6
    Should Contain    ${summary}    heater 0 %
    Should Contain    ${summary}    pump 0 %
    Should Contain    ${summary}    valve 0 % open


*** Keywords ***
Set Up The Plant
    [Documentation]    The BlackPill and its plant, with the module stand-in loaded but not started.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py

Next Plant Summary
    [Documentation]    The plant's next five-second summary: its virtual time, the boiler in C and the heater's share in %.
    ${line}=    Wait For Log Entry    plant: boiler    timeout=6
    ${t}=    Time Of    ${line}
    ${m}=    Evaluate    re.search(r'plant: boiler ([0-9.]+) C, heater (\\d+) %', $line)    modules=re
    ${boiler}=    Evaluate    float($m.group(1))
    ${heater}=    Evaluate    int($m.group(2))
    RETURN    ${t}    ${boiler}    ${heater}
