*** Comments ***
The other half of fault_traps.robot (faults-and-watchdog.md section 14): the traps must not fire in a normal image. A file of its own
because it watches a minute of virtual time, as long as the rest of fault_traps.robot together, and the files run in
parallel.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Test Cases ***
A Normal Build Runs Without A Trap
    [Documentation]    The traps are on from early in setup() and the task guard moves at every switch. A minute of the
    ...    normal image (boot check, link-loss stop, every task running) must not stop the controller.
    Set Up The BlackPill
    ${record}=    Wait For Log Entry    ${RECORD}    timeout=1
    Should Contain    ${record}    REASON=0x00000000
    # keep=true: these two waits leave the lines before their match in the log tester, so that a fault or a reset before
    # them still fails the check below.
    Wait For Log Entry    Initialization done    timeout=15    keep=true
    Wait For Log Entry    Ping timeout detected. Turning off heater and pump for safety.    timeout=25    keep=true
    Should Not Be In Log    == (HardFault|MemManage|BusFault|UsageFault)_Handler|== gm_failsafe_stop|== bootloader Reset_Handler
    ...    timeout=35    treatAsRegex=true
