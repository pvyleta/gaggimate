*** Comments ***
Stage 4b of fork/docs/side-quests/SQ-07-simulate-the-machine.md;
gap G2 of fork/docs/side-quests/SQ-07/stage-3-feasibility.md section 5.
Reset flags (models/GaggiF411Rcc.cs, models/GaggiF411Iwdg.cs). The bootloader copies RCC_CSR's reset
flags to BKP18R (and their complement to BKP19R) for the application, clears them with RMVF, and counts a watchdog reset of
an image on trial as a failed trial (decide(), firmware-update.md 13.8). Renode's stock RCC always read power-on, pin and
brown-out, and ignored RMVF, so a watchdog reset never showed as one. The software reset (SFTRSTF) is in clocks.robot.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Test Cases ***
Power-On Flags Reach The Application And Are Cleared
    [Documentation]    The hooks log RCC_CSR at the bootloader's first instruction and BKP18R/BKP19R at the application's,
    ...    before either reads and clears them.
    Set Up The BlackPill
    ${reset}=    Wait For Log Entry    == bootloader Reset_Handler    timeout=1
    Should Contain    ${reset}    RCC_CSR=0x0E000000
    ${start}=    Wait For Log Entry    == slot A Reset_Handler    timeout=1
    Should Contain    ${start}    BKP18R=0x0E000000 BKP19R=0xF1FFFFFF
    # RMVF cleared them, and only a reset sets them again.
    ${csr}=    Value Of    sysbus ReadDoubleWord ${RCC_CSR}
    ${flags}=    Evaluate    ${csr} & 0xFE000000
    Should Be Equal As Integers    ${flags}    0    RCC_CSR 0x${csr}: RMVF should have cleared the reset flags

A Watchdog Reset Counts As A Failed Trial
    [Documentation]    Slot A on trial (its confirm word erased). The bootloader writes its first boot word, BOOT_CLEAN,
    ...    through the flash model. The application starts, then hangs (the CPU halted from the monitor), so nothing
    ...    reloads the watchdog: after its 2 s it resets the chip with IWDGRSTF. The bootloader hands IWDGRSTF and PINRSTF
    ...    on, counts the failed trial in the second boot word (BOOT_FAILURE) and starts the image again.
    Set Up The BlackPill
    Execute Command    flash_controller Fill ${H_CONFIRMED} 4 0xFFFFFFFF
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Flash Word Should Be    ${H_BOOTS_0}    1
    Flash Word Should Be    ${H_BOOTS_1}    0xFFFFFFFF
    Execute Command    cpu IsHalted true
    Wait For Log Entry    the watchdog ran out    timeout=4
    ${reset}=    Wait For Log Entry    == bootloader Reset_Handler    timeout=1
    Should Contain    ${reset}    RCC_CSR=0x24000000
    ${start}=    Wait For Log Entry    == slot A Reset_Handler    timeout=1
    Should Contain    ${start}    BKP18R=0x24000000 BKP19R=0xDBFFFFFF
    # Written by the bootloader before it started the image; nothing changes it after.
    Flash Word Should Be    ${H_BOOTS_1}    2
    Flash Should Report No Error
