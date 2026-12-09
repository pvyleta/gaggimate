*** Comments ***
Stage 4b of fork/docs/side-quests/SQ-07-simulate-the-machine.md;
gap G1 of fork/docs/side-quests/SQ-07/stage-3-feasibility.md section 5.
The F411's flash interface (models/GaggiF411Flash.cs) under the real bootloader's update mode. The
test sends requests on J1 with j1.py, as the module would, and checks the bootloader's answers and what is left in flash.
With Renode's stock flash controller the first test fails (sectors 4 and 5 only partly erased) and so does the second (a
write over unerased flash lands in full).


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Test Cases ***
The Bootloader Installs An Image Over J1 Into A Slot Full Of Junk
    [Documentation]    Slot A holds junk, so the bootloader finds no valid slot and waits in its update mode. The test sends
    ...    it the real slot A image (BEGIN, the DATA chunks, END). The bootloader erases sectors 1 to 5 as the chunks
    ...    reach them, programs and reads back every word, checks the image and writes the header, then resets and starts
    ...    the new image on trial. Every sector of the slot is erased once, and nothing of the junk is left past the image.
    Set Up The BlackPill
    Execute Command    flash_controller Fill ${SLOT_A} ${SLOT_A_SIZE} 0x5AA55AA5
    Create Terminal Tester    sysbus.usart2    binaryMode=true
    Wait For The Update Mode

    Send On J1 And Expect    j1_begin $slot
    # The first chunk erases sector 1, 16 KB: BSY for 250 ms of virtual time at 32-bit parallelism (DS10314 Rev 8 Table 45).
    ${answer}=    Execute Command    j1_data $slot 0
    Wait For Log Entry    erase of sector 1 (16 KB) started: 250 ms    timeout=1
    Wait For Log Entry    erase done: sector 1, 250.000 ms after STRT    timeout=1
    Wait For Bytes On Uart    ${answer.strip()}    timeout=1
    ${chunks}=    Value Of    j1_chunks $slot
    FOR    ${i}    IN RANGE    1    ${chunks}
        Send On J1 And Expect    j1_data $slot ${i}
    END
    Send On J1 And Expect    j1_end $slot

    # 100 ms after its answer the bootloader resets; the next boot starts the new image, on trial.
    Wait For Log Entry    == bootloader Reset_Handler    timeout=1
    Wait For Log Entry    == slot A Reset_Handler    timeout=1
    Wait For Log Entry    Initialization done    timeout=10
    Wait For Log Entry    slot A: image .*, seq 1, on trial    timeout=2    treatAsRegex=true    pauseEmulation=true

    FOR    ${sector}    IN    1    2    3    4    5
        ${erases}=    Value Of    flash_controller EraseCount ${sector}
        Should Be Equal As Integers    ${erases}    1    sector ${sector} erased ${erases} times
    END
    FOR    ${sector}    IN    0    6    7
        ${erases}=    Value Of    flash_controller EraseCount ${sector}
        Should Be Equal As Integers    ${erases}    0    sector ${sector} outside the slot was erased
    END
    ${size}=    Value Of    j1_size $slot
    ${tail}=    Evaluate    (${SLOT_A_IMAGE} + ${size} + 3) // 4 * 4
    ${length}=    Evaluate    ${SLOT_A} + ${SLOT_A_SIZE} - ${tail}
    ${left}=    Value Of    flash_controller CountNotErased ${tail} ${length}
    Should Be Equal As Integers    ${left}    0    ${left} words of junk left in slot A past the image
    Flash Should Report No Error

A Write Over Unerased Flash Reads Back Wrong
    [Documentation]    On the chip a write can only clear bits and sets no error flag (no ECC on the F4), so a word written
    ...    over a programmed one reads back wrong. The test leaves programmed words where the second chunk goes; the
    ...    bootloader's read-back catches them and it refuses the chunk (WRITE_FAILED, REASON_PROGRAM).
    Set Up The BlackPill
    Leave No Valid Slot
    Create Terminal Tester    sysbus.usart2    binaryMode=true
    Wait For The Update Mode
    Send On J1 And Expect    j1_begin $slot
    Send On J1 And Expect    j1_data $slot 0
    # Sector 1 is erased now; chunk 1 lands at image offset 1024, inside it.
    ${at}=    Evaluate    ${SLOT_A_IMAGE} + 1024
    Execute Command    flash_controller Fill ${at} 1024 0
    Send On J1 And Expect Answer    j1_data $slot 1    2    3    3
    Flash Should Report No Error

Injected Faults Reach The Bootloader
    [Documentation]    The fault injection stage 5 will use: an erase that leaves a word unerased or sets an error flag, a
    ...    program that reads back wrong or sets an error flag. Each makes the bootloader refuse the chunk with the matching
    ...    reason (REASON_ERASE 2, REASON_PROGRAM 3); with no fault left, the same chunk goes through.
    Set Up The BlackPill
    Leave No Valid Slot
    Create Terminal Tester    sysbus.usart2    binaryMode=true
    Wait For The Update Mode
    Send On J1 And Expect    j1_begin $slot
    Execute Command    flash_controller FailNextErase
    Send On J1 And Expect Answer    j1_data $slot 0    2    3    2
    Send On J1 And Expect    j1_begin $slot
    Execute Command    flash_controller FailNextErase 0x10
    Send On J1 And Expect Answer    j1_data $slot 0    2    3    2
    Send On J1 And Expect    j1_begin $slot
    Execute Command    flash_controller FailNextProgram
    Send On J1 And Expect Answer    j1_data $slot 0    2    3    3
    Send On J1 And Expect    j1_begin $slot
    Execute Command    flash_controller FailNextProgram 0x80
    Send On J1 And Expect Answer    j1_data $slot 0    2    3    3
    Send On J1 And Expect    j1_begin $slot
    Send On J1 And Expect    j1_data $slot 0

A Reset During An Erase Leaves The Sector Torn
    [Documentation]    A reset halfway through erasing sector 1 leaves its first half erased and the rest as it was. The
    ...    slot stays invalid, so the bootloader comes back to its update mode.
    Set Up The BlackPill
    Leave No Valid Slot
    Create Terminal Tester    sysbus.usart2    binaryMode=true
    Wait For The Update Mode
    Send On J1 And Expect    j1_begin $slot
    Execute Command    flash_controller ResetDuringNextErase 0.5
    Execute Command    j1_data $slot 0
    # The reset takes effect at Renode's next synchronisation point, a few microseconds after the half: 8,192 bytes or a few more.
    Wait For Log Entry    reset during the erase of sector 1: 8[12][0-9][0-9] of 16384 bytes erased    timeout=1    treatAsRegex=true
    Wait For Log Entry    == bootloader Reset_Handler    timeout=1
    Wait For Log Entry    == bootloader update mode    timeout=1    pauseEmulation=true
    ${left}=    Value Of    flash_controller CountNotErased 0x4000 0x2000
    Should Be Equal As Integers    ${left}    0
    ${old}=    Value Of    flash_controller CountNotErased 0x6000 0x2000
    Should Not Be Equal As Integers    ${old}    0
