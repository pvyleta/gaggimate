*** Comments ***
Stage 4b of fork/docs/side-quests/SQ-07-simulate-the-machine.md;
gap G3 of fork/docs/side-quests/SQ-07/stage-3-feasibility.md section 5.
DMA circular mode (models/GaggiF411Dma.cs). The bootloader's update mode receives J1 by DMA1 stream 5
into a 4 KB ring (boot_update.cpp); Renode's stock DMA stopped at the end of the buffer, so after 4,096 bytes nothing more
arrived and an update could not finish.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Test Cases ***
The J1 Helper Frames As The Module Does
    [Documentation]    j1.py against the bytes test/fork/test_frozen_link records for the module and the board (firmware-update.md
    ...    13.11), so the other tests speak the bootloader's real protocol.
    Execute Command    include @${CURDIR}/j1.py
    ${frame}=    Execute Command    j1_frame_hex "05"
    Should Be Equal    ${frame.strip()}    05 01 05 9B 7E 00
    ${frame}=    Execute Command    j1_frame_hex "01 04 76 02 00 00 11 22 33 44 55 66 77 88 99 AA BB CC DD EE FF"
    Should Be Equal    ${frame.strip()}    06 01 01 04 76 02 01 12 11 22 33 44 55 66 77 88 99 AA BB CC DD EE FF CE 66 00
    ${answer}=    Execute Command    j1_answer 1 0 0
    Should Be Equal    ${answer.strip()}    03 01 81 01 01 01 01 03 2F D8 00
    ${answer}=    Execute Command    j1_answer 2 0 1024
    Should Be Equal    ${answer.strip()}    03 01 82 01 02 04 01 03 0F CA 00
    ${answer}=    Execute Command    j1_answer 2 4 2048
    Should Be Equal    ${answer.strip()}    04 01 82 04 02 08 01 03 68 36 00

The Update Mode Receives Through The Ring Three Times Over
    [Documentation]    12,285 bytes of frame delimiters, which the link drops, paced as a busy wire would deliver them, then
    ...    a BEGIN that crosses the end of the ring for the third time. The bootloader answers it, and the stream is still
    ...    on, in circular mode, with NDTR where the ring's write position says.
    Set Up The BlackPill
    Ask For The Update Mode
    Create Terminal Tester    sysbus.usart2    binaryMode=true
    Wait For The Update Mode
    FOR    ${i}    IN RANGE    12
        Execute Command    j1_fill 1000 0
        Execute Command    emulation RunFor "0.025"
    END
    Execute Command    j1_fill 285 0
    # BEGIN with size 0: the bootloader refuses it (BEGIN_FAILED, REASON_SIZE) and changes nothing.
    ${request}=    Set Variable    01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
    Send On J1 And Expect Answer    j1_request "${request}"    1    2    1    timeout=1

    ${frame}=    Execute Command    j1_frame_hex "${request}"
    ${length}=    Get Length    ${frame.split()}
    ${received}=    Evaluate    12285 + ${length}
    ${ndtr}=    Evaluate    4096 - ${received} % 4096
    Word Should Be    ${DMA1_S5NDTR}    ${ndtr}
    ${cr}=    Value Of    sysbus ReadDoubleWord ${DMA1_S5CR}
    ${enabled}=    Evaluate    ${cr} & 0x101
    Should Be Equal As Integers    ${enabled}    0x101    DMA1 stream 5 CR 0x${cr}: EN and CIRC should both be set
