*** Comments ***
Stage 4c of SQ-07 (#92): the machine around the board. The plant (models/GaggiPlant.cs)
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
    ...    by two, as on the machine (L-180).
    Set Up The BlackPill
    ${line}=    Wait For Log Entry    Detected ZC frequency:    timeout=10
    ${hz}=    Evaluate    int(re.search(r'Detected ZC frequency: (\\d+)Hz', $line).group(1))    modules=re
    Should Be True    99 <= ${hz} <= 101    the controller counted ${hz} zero-crosses a second
    Wait For Log Entry    Detected 2 signals per wave, dividing down to    timeout=1
    # The plant's own count over its first five seconds.
    ${summary}=    Wait For Log Entry    plant: boiler    timeout=5
    Should Contain    ${summary}    zero-cross 100 Hz

The Heater Heats A Cold Boiler At Full Power
    [Documentation]    The stand-in brings J1 up and sends the display's default gains and a 93 C setpoint. Far below the
    ...    setpoint the controller runs the heater at full power, the boiler rises at about 1.4 C/s (L-167: 1.48
    ...    C/s on the machine), and the controller's own reports over J1 follow the plant's boiler. The whole heat-up and
    ...    the hold at the setpoint take over two minutes of virtual time, so boiler_hold.robot checks them, in the slow
    ...    tests (README.md).
    Set Up The Plant
    Execute Command    module_start ${SETPOINT}
    # The link comes up about a second before the controller takes commands, so the setpoint that turns the heater on is
    # the one the stand-in sends again 5 s after the link came up, as the module does (module.py).
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    j1 module: sent gains    timeout=1
    Wait For Log Entry    Initialization done    timeout=2
    Wait For Log Entry    plant: heater on    timeout=6
    # The first summary after the heater came on also covers the seconds before; the next two are at full power.
    Next Plant Summary
    ${t1}    ${b1}    ${h1}=    Next Plant Summary
    ${t2}    ${b2}    ${h2}=    Next Plant Summary
    Should Be True    ${h1} >= 95 and ${h2} >= 95    the heater ran ${h1} % and ${h2} % far below the setpoint
    ${rate}=    Evaluate    (${b2} - ${b1}) / (${t2} - ${t1})
    Should Be True    1.0 < ${rate} < 2.0    the boiler rose ${rate} C/s at full power

    # On a ramp the controller's reading trails the boiler: its filter moves a fifth of the way to each 250 ms sample
    # (ThermocoupleFilter.h), which lags 4 samples (1 s), the sample is up to 250 ms old, and the stand-in logs the last
    # report, sent every 250 ms. So the report shows the plant of 1.0 to 1.5 s before (1.01 s on 2026-12-09).
    ${report}=    Wait For Log Entry    j1 module: controller reports    timeout=6
    ${t}=    Time Of    ${report}
    ${reported}=    Evaluate    float(re.search(r'controller reports ([0-9.]+) C', $report).group(1))    modules=re
    ${plant}=    Evaluate    ${b2} + ${rate} * (${t} - ${t2})
    ${lag}=    Evaluate    (${plant} - ${reported}) / ${rate}
    Should Be True    0.75 < ${lag} < 1.75
    ...    the controller reports ${reported} C at ${t} s, the plant's boiler of ${lag} s before (now about ${plant} C)

The Outputs Go Off When The Pings Stop
    [Documentation]    Pins the 20 s link-loss stop (handlePingTimeout()) and stopOutputs()'s heater, pump, valve and
    ...    alt relay (SSR2) writes. With the heater at full power, the valve open, the pump at full power and the alt relay
    ...    on, the stand-in stops pinging but keeps the link up, as a module whose application hangs. The controller keeps
    ...    its outputs for 20 s after the last ping, then turns them off (the link-loss stop) and they stay off.
    Set Up The Plant
    Execute Command    module_start ${SETPOINT}
    ${up}=    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    plant: heater on    timeout=6    pauseEmulation=true
    Execute Command    module_valve 1
    # Full power: PSM then holds the pump's gate high at every decision, so the gate falls only at the stop.
    Execute Command    module_pump 100
    Execute Command    module_alt 1
    # keep=true: the valve and the alt relay come on at once, the pump at PSM's next decision, in any order.
    Wait For Log Entry    plant: valve open    timeout=1    keep=true
    Wait For Log Entry    plant: alt on    timeout=1    keep=true
    Wait For Log Entry    plant: pump on    timeout=1    keep=true
    # The pings stop right after one, so that the stop is timed from the last message the controller took as a sign
    # of life (handlePing(): a ping or a setpoint, pump or relay command). Ping 6 is logged about 10 s after the link
    # came up, after the commands above and after the 8 s in which the stand-in re-sends the gains, so no frame is
    # waiting for an ACK and the ping leaves in the step that logs it (module.py). The emulation pauses at its line,
    # and the pings stop before the stand-in's next step.
    ${ping}=    Wait For Log Entry    j1 module: ping 6 t=    timeout=12    pauseEmulation=true
    Execute Command    module_pings 0
    Wait For Log Entry    j1 module: pings and commands stop, after ping 6 t=    timeout=1
    ${t_up}=    Time Of    ${up}
    ${from}=    Time Of    ${ping}
    Should Be True    ${from} - ${t_up} > 8.0    ping 6 at ${from} s, within 8 s of the link up at ${t_up} s

    # The controller trips at its first loop pass once (now - lastPingTime) / 1000 > 20 in whole seconds: 21.0 s after
    # the ping plus up to one pass (about 250 ms) and the ping's few ms on the way. The heater runs at full power until
    # then, so its first "off" is the stop.
    ${heater}=    Wait For Log Entry    plant: heater off    timeout=25
    ${valve}=    Wait For Log Entry    plant: valve closed    timeout=1
    # stopOutputs() switches the alt relay last, after the valve, and the stop's line follows.
    ${alt}=    Wait For Log Entry    plant: alt off    timeout=1
    ${stop}=    Wait For Log Entry    Ping timeout detected. Turning off heater and pump for safety.    timeout=1
    # The controller mutes the link for 2 s at the stop; once it is back it tells the module, about 2.2 s after the
    # stop, before the plant calls the pump off.
    Wait For Log Entry    j1 module: controller error 5 (ping timeout)    timeout=4
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=2
    ${t_heater}=    Time Of    ${heater}
    ${t_valve}=    Time Of    ${valve}
    ${t_alt}=    Time Of    ${alt}
    ${t_stop}=    Time Of    ${stop}
    ${t_pump}=    Time Of    ${pump}
    # 20.99, not 21.0: millis() counts whole milliseconds. The upper bound leaves 0.15 s on top of one pass, and a
    # timeout of 21 s (a stop 22 s after the ping) would fail it.
    ${waited}=    Evaluate    ${t_stop} - ${from}
    Should Be True    20.99 <= ${waited} < 21.4    the link-loss stop came ${waited} s after the last ping
    Should Be True    0 <= ${t_stop} - ${t_heater} < 0.1    the heater went off at ${t_heater} s, the stop logged at ${t_stop} s
    Should Be True    0 <= ${t_stop} - ${t_valve} < 0.1    the valve closed at ${t_valve} s, the stop logged at ${t_stop} s
    Should Be True    0 <= ${t_stop} - ${t_alt} < 0.1
    ...    the alt relay went off at ${t_alt} s, the stop logged at ${t_stop} s
    # The pump counts as off once its gate has stayed low for 2.5 s (GaggiPlant.cs). At full power PSM writes the gate
    # high at every decision (every 20 ms), so only the stop drives it low: stopOutputs() cuts it (setPower(0), then
    # gm_pump_gate_off()) before the valve, so 0 to 0.1 s before the stop's line, which follows stopOutputs(). The plant
    # logs the pump off at its first 10 ms step at least 2.5 s after the fall: 2.4 to 2.511 s after the line, plus at
    # most one Renode quantum (100 us by default) in the step's stamp. 2.52 leaves 9 ms over that; a gate still high
    # 20 ms after the line fails it. safety.resource, The Pump Had No Pulse After The Stop, has the same bound.
    ${after}=    Evaluate    ${t_pump} - ${t_stop}
    Log To Console    ${TEST NAME}: the pump went off ${after} s after the stop's line
    Should Be True    2.4 <= ${after} < 2.52    the pump went off at ${t_pump} s, ${after} s after the stop's line

    # Nothing comes on again.
    Should Not Be In Log    plant: (heater on|pump on|valve open|alt on)    timeout=10    treatAsRegex=true
    ...    pauseEmulation=true
    # The first summary after the stop still covers the seconds before it; the next one is all after.
    Wait For Log Entry    plant: boiler    timeout=5
    ${summary}=    Wait For Log Entry    plant: boiler    timeout=6
    Should Contain    ${summary}    heater 0 %
    Should Contain    ${summary}    pump 0 %
    Should Contain    ${summary}    valve 0 % open
    # The module is told the same: the last PID output is not reported for a heater that is off.
    ${report}=    Wait For Log Entry    j1 module: controller reports    timeout=6
    Should Contain    ${report}    (heater 0 %)
