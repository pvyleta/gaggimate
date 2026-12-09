*** Comments ***
Stage 4b of docs/fork/side-quests/SQ-07-simulate-the-machine.md;
gap G4 of docs/fork/side-quests/SQ-07/stage-3-feasibility.md section 5.
Clocks that follow the RCC (models/GaggiF411Rcc.cs). SysTick, the DWT cycle counter and the CPU's
instruction rate follow HCLK: 16 MHz (HSI) out of reset, 25 MHz (the crystal) in the bootloader's update mode, 96 MHz (PLL)
in the application. Stage 3 had SysTick fixed at 96 MHz, so the update mode's 30 s took 7.8 s.


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Test Cases ***
Clocks Follow The Application To 96 MHz
    [Documentation]    Out of reset everything runs at 16 MHz; once STM32duino's start-up has set the PLL (25 MHz crystal,
    ...    M 25, N 192, P 2), at 96 MHz.
    Set Up The BlackPill
    Clocks Should Be    16000000
    Wait For Log Entry    Initialization done    timeout=10    pauseEmulation=true
    Clocks Should Be    96000000

The Update Mode Counts 30 s At 25 MHz
    [Documentation]    The application's request (BKP17R) sends the bootloader into its update mode, which runs from the
    ...    25 MHz crystal and counts milliseconds on SysTick. With nothing on J1 and a slot that can start, it gives up after
    ...    30 s (GIVE_UP_MS) and resets by NVIC_SystemReset; the next boot hands SFTRSTF and PINRSTF on (G2).
    Set Up The BlackPill
    Ask For The Update Mode
    ${update}=    Wait For Log Entry    == bootloader update mode    timeout=1    pauseEmulation=true
    Execute Command    emulation RunFor "0.001"
    Clocks Should Be    25000000
    ${reset}=    Wait For Log Entry    == bootloader Reset_Handler    timeout=31
    ${from}=    Time Of    ${update}
    ${to}=    Time Of    ${reset}
    ${after}=    Evaluate    ${to} - ${from}
    Should Be True    30.0 <= ${after} < 30.01    the update mode reset ${after} s after it started
    # The flags as the bootloader is about to read them, and as it hands them on in BKP18R and BKP19R.
    Should Contain    ${reset}    RCC_CSR=0x14000000
    ${start}=    Wait For Log Entry    == slot A Reset_Handler    timeout=1
    Should Contain    ${start}    BKP18R=0x14000000 BKP19R=0xEBFFFFFF
