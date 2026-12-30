*** Comments ***
The thermal-runaway stop (AGENTS.md hard rule 1) with the machine around the board: part of safety.robot, whose comments
say how these tests work and where each safety path is tested. A file of its own because each test watches the stop
hold for 15 s, and the files run in parallel.


*** Settings ***
Resource            ${CURDIR}/common.resource
Resource            ${CURDIR}/safety.resource


*** Test Cases ***
A Thermocouple Reading Open Circuit Trips The Runaway Stop
    [Documentation]    Pins the 10-of-20 failed reads cut-off and thermalRunawayShutdown()'s pump, valve and alt relay
    ...    (SSR2) writes. With the heater at full power, the valve open, the pump at full power and the alt relay on, the
    ...    thermocouple reads open circuit, as when a wire comes off. Max31855Thermocouple reads it every 250 ms and
    ...    carries on while fewer than 10 of its last 20 reads failed: the 10th failed read puts it in error, and the
    ...    heater task turns the heater off at its next pass. The pass after that, 250 ms later, calls the
    ...    thermal-runaway stop, which turns off the pump, the valve and the alt relay and tells the module (error 4).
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
    ${alt}=    Wait For Log Entry    plant: alt off    timeout=1
    Wait For Log Entry    j1 module: controller error 4 (thermal runaway)    timeout=1
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=3    pauseEmulation=true
    ${t_first}=    Time Of    ${first}
    ${t_heater}=    Time Of    ${heater}
    ${t_trip}=    Time Of    ${trip}
    ${t_valve}=    Time Of    ${valve}
    ${t_alt}=    Time Of    ${alt}
    ${t_pump}=    Time Of    ${pump}
    # Nine more failed reads, 250 ms apart, then the heater task's next pass (every 10 ms). The heater was at full power,
    # so its first "off" is this one.
    ${after}=    Evaluate    ${t_heater} - ${t_first}
    Should Be True    2.24 <= ${after} < 2.27    the heater went off ${after} s after the first failed read
    ${after}=    Evaluate    ${t_trip} - ${t_first}
    Should Be True    2.49 <= ${after} < 2.52    the runaway stop came ${after} s after the first failed read
    Should Be True    0 <= ${t_valve} - ${t_trip} < 0.001    the valve closed at ${t_valve} s, the stop at ${t_trip} s
    Should Be True    0 <= ${t_alt} - ${t_trip} < 0.001    the alt relay went off at ${t_alt} s, the stop at ${t_trip} s
    The Pump Had No Pulse After The Stop    ${t_pump}    ${t_trip}
    Execute Command    gpioPortA.max31855 Fault 0
    The Runaway Stop Holds

A Thermocouple Fault From Boot Never Lets The Heater On
    [Documentation]    The thermocouple reads open circuit from power-on, so the controller never has a valid reading.
    ...    Max31855Thermocouple starts at 0 C, which counts as an error state, and Heater::loop() keeps the heater off
    ...    while it lasts (AGENTS.md hard rule 1: the heater held off until the sensor's first valid read). The stand-in
    ...    asks for 93 C as soon as the controller takes commands; the heater never comes on, and the 10th failed read
    ...    trips the thermal-runaway stop, which the module is told (error 4).
    Set Up The Plant
    Execute Command    gpioPortA.max31855 Fault 1
    Execute Command    module_start ${SETPOINT}
    # keep=true throughout, so that the check at the end sees every line since the start.
    Wait For Log Entry    Initialization done    timeout=15    keep=true    pauseEmulation=true
    # The gains the stand-in sent at link up came before the controller registered its handlers and were dropped, and
    # a heater without gains stays off whatever the sensor says. So send the ping, the gains and the setpoint again
    # here, where the controller takes them: from this line on only the sensor's error state keeps the heater off.
    Execute Command    module_pings 1
    ${sent}=    Wait For Log Entry    j1 module: pings and commands resume    timeout=1    keep=true
    ${failure}=    Wait For Log Entry    Thermocouple failure! Error Count: 10,    timeout=5    keep=true
    ${trip}=    Wait For Log Entry    Thermal runaway detected!    timeout=1    keep=true
    Wait For Log Entry    j1 module: controller error 4 (thermal runaway)    timeout=3    keep=true
    Should Contain    ${failure}    Temperature: 0.00
    # The monitor task starts before the pump's one-second zero-cross count in setup(), and trips 2.5 s after its first
    # read, so about 1.4 s after "Initialization done": the gains and the setpoint reached the controller well before
    # the stop latched, and what kept the heater off in between was the error state, not the stop.
    ${t_sent}=    Time Of    ${sent}
    ${t_trip}=    Time Of    ${trip}
    Should Be True    ${t_trip} - ${t_sent} > 0.5
    ...    the stop came at ${t_trip} s, only just after the gains and the setpoint were sent at ${t_sent} s
    Should Not Be In Log    plant: heater on    timeout=5

A Boiler Past 170 C Trips The Runaway Stop
    [Documentation]    Pins the 170 C cut-off (MAX_SAFE_TEMP) and thermalRunawayShutdown()'s pump and alt relay (SSR2)
    ...    writes. The heater's solid-state relay welds shut: the boiler heats at full power whatever the controller
    ...    drives (the plant's HeaterStuckOn). To save time it starts at 160 C, so the controller keeps its own heater
    ...    output off (the boiler is far above the 93 C setpoint); the pump runs at full power against the closed valve,
    ...    and the alt relay is on. Once the thermocouple's filtered reading passes MAX_SAFE_TEMP, 170 C, the next read
    ...    calls the thermal-runaway stop: the pump and the alt relay go off and the module is told (error 4). No software
    ...    reaches past a welded relay: the boiler goes on heating.
    Set Up The Plant
    Execute Command    gpioPortA.plant BoilerC 160
    Execute Command    module_start ${SETPOINT}
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Execute Command    module_pump 100
    Execute Command    module_alt 1
    # keep=true: the alt relay comes on at once, the pump at PSM's next decision, in either order.
    Wait For Log Entry    plant: alt on    timeout=1    keep=true
    Wait For Log Entry    plant: pump on    timeout=1    pauseEmulation=true
    Execute Command    gpioPortA.plant HeaterStuckOn true
    Wait For Log Entry    plant: heater SSR stuck on    timeout=1
    # About 1.3 C/s from just under 160 C, and the filter's lag of about a second.
    ${failure}=    Wait For Log Entry    Thermocouple failure!    timeout=20
    ${trip}=    Wait For Log Entry    Thermal runaway detected!    timeout=1
    ${alt}=    Wait For Log Entry    plant: alt off    timeout=1
    Wait For Log Entry    j1 module: controller error 4 (thermal runaway)    timeout=1
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=3
    Should Contain    ${failure}    Error Count: 0,
    ${reading}=    Evaluate    float(re.search(r'Temperature: ([0-9.]+)', $failure).group(1))    modules=re
    # The filter moves a fifth of the way to each new read, about 0.3 C a read here: the first reading over 170 C.
    Should Be True    170 < ${reading} < 170.5    the controller stopped at a reading of ${reading} C
    ${t_trip}=    Time Of    ${trip}
    ${t_alt}=    Time Of    ${alt}
    ${t_pump}=    Time Of    ${pump}
    # The valve stays closed here, so the alt relay, which the stop switches after the pump, times the stop's outputs.
    Should Be True    0 <= ${t_alt} - ${t_trip} < 0.001    the alt relay went off at ${t_alt} s, the stop at ${t_trip} s
    The Pump Had No Pulse After The Stop    ${t_pump}    ${t_trip}
    # The whole summary after the stop: the heater output off all the time, the pump off, the boiler still climbing.
    Wait For Log Entry    plant: boiler    timeout=6
    ${t1}    ${boiler1}    ${heater1}=    Next Plant Summary
    ${t2}    ${boiler2}    ${heater2}=    Next Plant Summary
    Should Be True    ${heater1} == ${heater2} == 0    the heater output was on for ${heater1} % and ${heater2} % of 5 s
    Should Be True    170 < ${boiler1} < ${boiler2}    the boiler was at ${boiler1} C at ${t1} s and ${boiler2} C at ${t2} s
    Execute Command    gpioPortA.plant HeaterStuckOn false
    Execute Command    gpioPortA.plant BoilerC 90
    The Runaway Stop Holds


*** Keywords ***
The Runaway Stop Holds
    [Documentation]    The thermal-runaway stop lasts until the controller restarts. With the cause gone and the
    ...    stand-in sending its whole state again (setpoint, valve, pump at full power, alt relay on), as the module does
    ...    when it resumes, nothing comes on for 15 s, and the thermocouple task goes on reporting the failure.
    Execute Command    module_pings 0
    Execute Command    module_pings 1
    Wait For Log Entry    j1 module: pings and commands resume    timeout=1
    Should Not Be In Log    ${ANY_OUTPUT_ON}    timeout=15    treatAsRegex=true
    Wait For Log Entry    Thermocouple failure!    timeout=1
