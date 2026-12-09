*** Settings ***
Documentation       What safety.robot and runaway.robot share: the module stand-in's setpoint, the plant's lines for an
...                 output coming on, and switching the outputs on as the module would.
Resource            ${CURDIR}/common.resource


*** Variables ***
${SETPOINT}             93
${ANY_OUTPUT_ON}        plant: (heater on|pump on|valve open|alt on)


*** Keywords ***
Switch On The Outputs
    [Documentation]    Once the controller takes commands (the caller has paused at "Initialization done"), as the module
    ...    would: the boiler setpoint, the valve open, the pump at half power. The heater comes on when the stand-in sends
    ...    the gains again, within a second. Leaves the emulation paused with all three on.
    Execute Command    module_setpoint ${SETPOINT}
    Execute Command    module_valve 1
    Execute Command    module_pump 50
    # keep=true: the valve and the pump come on in the same few milliseconds, in either order.
    Wait For Log Entry    plant: valve open    timeout=1    keep=true
    Wait For Log Entry    plant: pump on    timeout=1    keep=true
    Wait For Log Entry    plant: heater on    timeout=2    pauseEmulation=true
