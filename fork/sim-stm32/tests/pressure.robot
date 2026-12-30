*** Comments ***
T-72: the pressure reading when the ADS1015 stops answering. `i2c1.ads1015 Answering false` makes the model hang (writes
ignored, every read 0, so no conversion ever finishes) and true brings it back (models/GaggiAds1015.cs). Renode's I2C
controller model cannot make a transfer fail or hold SDA low, so the controller's steps fail here by the 10 ms conversion
timeout, not by an I2C error, and its line recovery clocks pins that nothing is connected to. What these tests show is the
rest: the failed steps counted, the recovery and its log, the pump held off, the reported pressure, the pressure sensor
error to the module and its clearing. Plausible numbers, not calibrated ones: "sim-tested" is not "verified on the
machine".


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Test Cases ***
A Pressure Target Stops When The ADC Stops Answering And Resumes When It Answers
    [Documentation]    The stand-in opens the valve and asks for 9 bar, as a profile's pressure phase. The ADC then stops
    ...    answering: the controller recovers the bus, holds the pump off within a few control passes, and after a second
    ...    raises error 66, which closes the valve and reaches the module. When the ADC answers again the samples come
    ...    back, and a second later the error clears with error 0.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    module_start 0
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    Initialization done    timeout=2
    Execute Command    module_valve 1
    Execute Command    module_pressure 9
    Wait For Log Entry    plant: valve open    timeout=1
    Wait For Log Entry    plant: pump on    timeout=1
    # Let the pressure build, then take the ADC away.
    ${summary}=    Wait For Log Entry    plant: boiler    timeout=6
    ${bar}=    Evaluate    float(re.search(r'%, ([0-9.]+) bar', $summary).group(1))    modules=re
    Should Be True    ${bar} > 3    the pump built ${bar} bar
    Wait For Log Entry    plant: boiler    timeout=6    pauseEmulation=true
    Execute Command    i2c1.ads1015 Answering false
    ${gone}=    Wait For Log Entry    ADS1015 hangs    timeout=1
    ${t_gone}=    Time Of    ${gone}

    # Three failed steps, then the first recovery at once.
    ${first}=    Wait For Log Entry    ADC I2C: 3 failed steps in a row; bus recovered    timeout=1
    Should Contain    ${first}    recovery 1, next no sooner than 500 ms
    ${t_first}=    Time Of    ${first}
    ${after}=    Evaluate    ${t_first} - ${t_gone}
    Should Be True    ${after} < 0.5    the first recovery came ${after} s after the ADC stopped

    # The error after a second without a sample, while the pump has its pressure target; the outputs go off with it.
    # stopOutputs() runs just before the error's line (checkPressureReading()), and the valve has stayed open since the
    # stand-in opened it (the stale reading holds only the pump off), so its first "closed" is the stop's.
    ${valve}=    Wait For Log Entry    plant: valve closed    timeout=3
    ${error}=    Wait For Log Entry    while the pump regulates on it: outputs off, error 66    timeout=1
    ${t_error}=    Time Of    ${error}
    ${t_valve}=    Time Of    ${valve}
    Should Be True    0 <= ${t_error} - ${t_valve} < 0.01    the valve closed at ${t_valve} s, the error logged at ${t_error} s
    ${waited}=    Evaluate    ${t_error} - ${t_gone}
    Should Be True    1.0 < ${waited} < 1.4    the error came ${waited} s after the ADC stopped
    Wait For Log Entry    j1 module: controller error 66 (pressure sensor)    timeout=3

    # The pump counts as off once its gate has stayed low for 2.5 s (GaggiPlant.cs): its last pulse was within a few control
    # passes of the reading going stale (100 ms), long before the error.
    ${pump}=    Wait For Log Entry    plant: pump off    timeout=4
    ${t_pump}=    Time Of    ${pump}
    ${last_pulse}=    Evaluate    ${t_pump} - 2.5 - ${t_gone}
    Should Be True    ${last_pulse} < 0.2    the pump's last pulse came ${last_pulse} s after the ADC stopped

    # Back again: the samples come at once (a chip that answers needs no recovery), and the error clears a second later.
    Wait For Log Entry    plant: boiler    timeout=6    pauseEmulation=true
    Execute Command    i2c1.ads1015 Answering true
    ${back}=    Wait For Log Entry    ADS1015 answers again    timeout=1
    ${t_back}=    Time Of    ${back}
    ${samples}=    Wait For Log Entry    Pressure samples again after none for    timeout=1
    ${t_samples}=    Time Of    ${samples}
    ${after}=    Evaluate    ${t_samples} - ${t_back}
    Should Be True    ${after} < 0.05    the samples came back ${after} s after the ADC
    Wait For Log Entry    ADC answers again after    timeout=1
    ${cleared}=    Wait For Log Entry    Pressure readings back for 1000 ms: error 66 cleared    timeout=2
    ${t_cleared}=    Time Of    ${cleared}
    ${took}=    Evaluate    ${t_cleared} - ${t_samples}
    Should Be True    1.0 <= ${took} < 1.3    the error cleared ${took} s after the samples came back
    Wait For Log Entry    j1 module: controller error 0 (none)    timeout=3

A Stale Reading Without A Pressure Target Raises No Error
    [Documentation]    In Standby the pump has no pressure or flow target: the ADC stopping is logged and recovered, the
    ...    reported pressure drops to 0, but no error goes to the module.
    Set Up The BlackPill
    Execute Command    include @${CURDIR}/module.py
    Execute Command    module_start 0
    Wait For Log Entry    j1 module: link up    timeout=10
    Wait For Log Entry    Initialization done    timeout=2    pauseEmulation=true
    # Some pressure left in the circuit, so that a reported 0 bar means something; it leaks away over about 20 s.
    Execute Command    gpioPortA.plant PressureBar 3
    # The stand-in reports every 5 s; the first report may be from before the pressure was set.
    Wait For Log Entry    j1 module: controller reports    timeout=6
    ${before}=    Wait For Log Entry    j1 module: controller reports    timeout=6    pauseEmulation=true
    ${bar}=    Evaluate    float(re.search(r'\\), ([0-9.]+) bar', $before).group(1))    modules=re
    Should Be True    ${bar} > 1    the controller reported ${bar} bar
    Execute Command    i2c1.ads1015 Answering false
    Wait For Log Entry    ADS1015 hangs    timeout=1
    Wait For Log Entry    ADC I2C: 3 failed steps in a row; bus recovered    timeout=1
    ${report}=    Wait For Log Entry    j1 module: controller reports    timeout=6
    Should Contain    ${report}    ), 0.00 bar,
    Should Not Be In Log    controller error 66    timeout=5
