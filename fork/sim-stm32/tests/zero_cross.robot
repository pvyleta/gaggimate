*** Comments ***
T-71: the zero-cross watchdog of the pump's gate (faults-and-watchdog.md section 6). The plant (models/GaggiPlant.cs) pulses the
mains zero-cross into PA0, 100 times a second at 50 Hz, and `gpioPortA.plant MainsHz 0` stops it, as a failed detector
would; the module stand-in (module.py) keeps J1 up and asks for the pump. The gate is PA1, read from GPIOA's output data
register; the plant logs the pump as on at the gate's first rise and as off only 2.5 s after its last fall, so the times
here come from register reads 1 ms apart and from the controller's own lines. run.sh marks each call of gm_pump_gate_off()
with GPIOA_ODR as it was at the call.

Turning mains off in the plant also takes the power from its pump (it pumps nothing without mains). On the machine the
case this card is about keeps mains on the triac while the detector fails; the firmware sees the same thing either way: no
more edges with the gate high.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
${GPIOA_ODR}                0x40020014
${TRIP_LINE}                No zero-cross edge for
${GATE_OFF}                 == gm_pump_gate_off
${SETPOINT}                 93


*** Test Cases ***
The Pump Runs On 50 Hz Mains Without A Trip
    [Documentation]    Full power for 10 s, then half power for 10 s: the watchdog never trips, and the controller keeps
    ...    the pump under PSM's control.
    Start With The Module
    Execute Command    module_pump 100
    Wait For Log Entry    plant: pump on    timeout=1
    Should Not Be In Log    ${TRIP_LINE}    timeout=10    pauseEmulation=true
    Execute Command    module_pump 50
    # The stand-in logs the command; everything before it, the plant's summaries at full power too, leaves the tester.
    Wait For Log Entry    j1 module: pump 50 %    timeout=0.001
    Should Not Be In Log    ${TRIP_LINE}    timeout=10
    # The plant sums up every 5 s: the first summary after the change may still cover some of the full-power time.
    Wait For Log Entry    plant: boiler    timeout=1
    ${summary}=    Wait For Log Entry    plant: boiler    timeout=6
    Should Match Regexp    ${summary}    pump (4[5-9]|5[0-5]) %
    Should Not Be In Log    j1 module: controller error    timeout=0.001

The Gate Goes Low Within 27 ms When The Zero-Cross Stops
    [Documentation]    The gap of finding 3: the pump runs and the edges stop. The tick must drive PA1 low 26 or 27 ms after
    ...    the last edge, which came at most 10 ms before the plant's mains went off; the controller logs the fault,
    ...    turns the heater and the valve off with it, and reports error 64. Edges that come back, and the stand-in still
    ...    asking for the pump, must not raise the gate.
    # Start With The Module, paused where the controller takes commands, as safety.resource's Switch On The Outputs is.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    module_start 0
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    Initialization done    timeout=2    pauseEmulation=true
    # The heater (full power on a cold boiler, so it stays on) and the valve on too, so that the stop has them to turn
    # off. The heater comes on when the stand-in sends the gains again, within a second.
    Execute Command    module_setpoint ${SETPOINT}
    Execute Command    module_valve 1
    Execute Command    module_pump 100
    # keep=true: the valve and the pump come on in the same few milliseconds, in either order.
    Wait For Log Entry    plant: valve open    timeout=1    keep=true
    Wait For Log Entry    plant: pump on    timeout=1    keep=true
    Wait For Log Entry    plant: heater on    timeout=2    pauseEmulation=true
    Execute Command    emulation RunFor "0.1"
    Gate Should Be    1
    Execute Command    gpioPortA.plant MainsHz 0
    ${after}=    Set Variable    0
    WHILE    ${after} < 40
        Execute Command    emulation RunFor "0.001"
        ${after}=    Evaluate    ${after} + 1
        ${high}=    Gate Level
        IF    ${high} == 0    BREAK
    END
    Should Be True    16 <= ${after} <= 28    the gate went low ${after} ms after the mains went off
    Log To Console    the gate went low ${after} ms after the plant's mains went off
    Wait For Log Entry    ${TRIP_LINE} 26 ms with the gate high and the pump on    timeout=1
    # The loop pass that logs the trip calls zeroCrossShutdown(): stopOutputs(), then its line. The heater and the valve
    # stayed on until then, so their first "off" after the trip line is the stop's.
    ${heater}=    Wait For Log Entry    plant: heater off    timeout=1    keep=true
    ${valve}=    Wait For Log Entry    plant: valve closed    timeout=1    keep=true
    ${lost}=    Wait For Log Entry    Zero-cross lost with the pump on    timeout=1
    ${t_heater}=    Time Of    ${heater}
    ${t_valve}=    Time Of    ${valve}
    ${t_lost}=    Time Of    ${lost}
    Should Be True    0 <= ${t_lost} - ${t_heater} < 0.01    the heater went off at ${t_heater} s, the stop logged at ${t_lost} s
    Should Be True    0 <= ${t_lost} - ${t_valve} < 0.01    the valve closed at ${t_valve} s, the stop logged at ${t_lost} s
    Wait For Log Entry    j1 module: controller error 64 (zero-cross lost)    timeout=3
    Execute Command    gpioPortA.plant MainsHz 50
    Execute Command    module_pump 100
    Should Not Be In Log    plant: pump on    timeout=5
    Gate Should Be    0
    Should Not Be In Log    ${TRIP_LINE}    timeout=0.001

An Off Command Drives The Gate Low At Once
    [Documentation]    The pump runs at full power, so the gate is high; then the stand-in asks for 0. DimmedPump::setPower
    ...    drives the gate low itself, through gm_pump_gate_off(), with the gate still high as it is called, rather than
    ...    leaving it to PSM's next edge.
    Start With The Module
    Execute Command    module_pump 100
    Wait For Log Entry    plant: pump on    timeout=1
    Execute Command    module_pump 0
    ${call}=    Wait For Log Entry    ${GATE_OFF}    timeout=1    pauseEmulation=true
    ${was}=    Evaluate    int(re.search(r' ODR=0x([0-9A-Fa-f]+)', $call).group(1), 16) >> 1 & 1    modules=re
    Should Be Equal As Integers    ${was}    1    the gate was already low when gm_pump_gate_off() was called
    # The pause comes as the hook fires, before the function's first instruction. 1 ms later it has long returned; PSM
    # decides only every 20 ms, so its own write rarely falls in between (Renode's RunFor overflowed at 10 us).
    Execute Command    emulation RunFor "0.001"
    Gate Should Be    0
    Should Not Be In Log    ${TRIP_LINE}    timeout=1

The Link-Loss Stop Drives The Gate Low At Once
    [Documentation]    With the pump at full power, the stand-in stops pinging. The controller's link-loss stop calls
    ...    stopOutputs(), which drives the gate low through gm_pump_gate_off() at the stop itself.
    Start With The Module
    Execute Command    module_pump 100
    Wait For Log Entry    plant: pump on    timeout=1    pauseEmulation=true
    Execute Command    module_pings 0
    # stopOutputs() runs before the stop's log line, so the cut comes first.
    ${call}=    Wait For Log Entry    ${GATE_OFF}    timeout=25
    ${stop}=    Wait For Log Entry    Ping timeout detected. Turning off heater and pump for safety.    timeout=1
    ...    pauseEmulation=true
    ${t_stop}=    Time Of    ${stop}
    ${t_call}=    Time Of    ${call}
    Should Be True    0 <= ${t_stop} - ${t_call} < 0.01    the gate cut at ${t_call} s, the stop logged at ${t_stop} s
    Gate Should Be    0
    Should Not Be In Log    ${TRIP_LINE}    timeout=1

No Mains At Boot Keeps The Pump Off Until Mains Comes
    [Documentation]    As on the bench, and once at a power-on on the machine (L-172): no edges since boot. Asking
    ...    for the pump changes nothing and raises no fault, as before T-71. The sim gives one stray edge as PSM sets up
    ...    PA0 and attaches its interrupt (with no mains PA0 stays low here, since Renode applies no pull-up; the mechanism
    ...    was not traced), and a lone edge must not count as mains. Mains that comes later arms the watchdog, and the pump
    ...    runs.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    gpioPortA.plant MainsHz 0
    Execute Command    module_start 0
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    Detected ZC frequency: 0Hz    timeout=3
    Wait For Log Entry    Initialization done    timeout=2
    Execute Command    module_pump 100
    Should Not Be In Log    plant: pump on    timeout=5
    Gate Should Be    0
    Should Not Be In Log    ${TRIP_LINE}    timeout=0.001
    Execute Command    gpioPortA.plant MainsHz 50
    Wait For Log Entry    plant: pump on    timeout=1
    Should Not Be In Log    ${TRIP_LINE}    timeout=5


*** Keywords ***
Start With The Module
    [Documentation]    The BlackPill, its plant on 50 Hz mains and the module stand-in with the heater off, up to the point
    ...    where the controller takes commands: the stand-in sends its whole state again 5 s after the link came up, and the
    ...    controller drops what arrives before "Initialization done".
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    module_start 0
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    Initialization done    timeout=2

Gate Level
    ${odr}=    Value Of    sysbus ReadDoubleWord ${GPIOA_ODR}
    ${bit}=    Evaluate    (${odr} >> 1) & 1
    RETURN    ${bit}

Gate Should Be
    [Arguments]    ${expected}
    ${bit}=    Gate Level
    Should Be Equal As Integers    ${bit}    ${expected}    PA1, the pump's gate
