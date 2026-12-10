*** Comments ***
Register-level checks of the models' edge cases that the real firmware does not reach: what a driver written differently
from ours, or a test's fault injection, would meet. Stage 4b of
fork/docs/side-quests/SQ-07-simulate-the-machine.md. Every step is a register access from the
monitor at virtual time 0, except where a test must let virtual time pass (with the CPU held).


*** Settings ***
Resource            ${CURDIR}/common.resource


*** Variables ***
${FLASH_KEYR}               0x40023C04
${FLASH_CR}                 0x40023C10
${IWDG_KR}                  0x40003000
${IWDG_PR}                  0x40003004
${IWDG_RLR}                 0x40003008
${RCC_CR}                   0x40023800
${RCC_PLLCFGR}              0x40023804
${RCC_CFGR}                 0x40023808
${TIM3_CR1}                 0x40000400
${TIM3_SR}                  0x40000410
${TIM3_EGR}                 0x40000414
${TIM3_PSC}                 0x40000428
${TIM3_ARR}                 0x4000042C


*** Keywords ***
Unlock The Flash
    Execute Command    sysbus WriteDoubleWord ${FLASH_KEYR} 0x45670123
    Execute Command    sysbus WriteDoubleWord ${FLASH_KEYR} 0xCDEF89AB

Fire One Shot Of TIM3
    [Documentation]    Arms a one-shot of `arr` ticks of 1 us with ARR, UG and CEN, then checks that it has not fired after
    ...    `before` seconds and has after `after` more.
    [Arguments]    ${arr}    ${before}    ${after}
    Execute Command    sysbus WriteDoubleWord ${TIM3_ARR} ${arr}
    Execute Command    sysbus WriteDoubleWord ${TIM3_EGR} 1
    Execute Command    sysbus WriteDoubleWord ${TIM3_SR} 0
    Execute Command    sysbus WriteDoubleWord ${TIM3_CR1} 0x89
    Execute Command    emulation RunFor "${before}"
    Bits Should Be    ${TIM3_SR}    1    0
    Execute Command    emulation RunFor "${after}"
    Bits Should Be    ${TIM3_SR}    1    1
    Bits Should Be    ${TIM3_CR1}    1    0

Bits Should Be
    [Arguments]    ${address}    ${mask}    ${expected}
    ${value}=    Value Of    sysbus ReadDoubleWord ${address}
    ${bits}=    Evaluate    ${value} & ${mask}
    Should Be Equal As Integers    ${bits}    ${expected}    ${address} is 0x${value}, bits ${mask} should be ${expected}


*** Test Cases ***
The Keys Unlock The Flash
    Set Up The BlackPill
    Bits Should Be    ${FLASH_CR}    0x80000000    0x80000000
    Unlock The Flash
    Bits Should Be    ${FLASH_CR}    0x80000000    0

Writing LOCK Locks The Flash Without A Read First
    [Documentation]    No read of FLASH_CR between the keys and the write: a read would refresh the stored LOCK bit and
    ...    hide a handler that acts only when the bit changes.
    Set Up The BlackPill
    Unlock The Flash
    Execute Command    sysbus WriteDoubleWord ${FLASH_CR} 0x80000000
    Bits Should Be    ${FLASH_CR}    0x80000000    0x80000000
    # Writing 0 does not unlock it: only the key sequence does.
    Execute Command    sysbus WriteDoubleWord ${FLASH_CR} 0x00000000
    Bits Should Be    ${FLASH_CR}    0x80000000    0x80000000

A Reset While A Word Is Programmed Leaves It As It Was
    Set Up The BlackPill
    Unlock The Flash
    Execute Command    sysbus WriteDoubleWord ${FLASH_CR} 0x201
    Execute Command    sysbus WriteDoubleWord 0x08060000 0x12345678
    Word Should Be    0x08060000    0x12345678
    Bits Should Be    ${FLASH_SR}    0x10000    0x10000
    Execute Command    machine Reset
    Word Should Be    0x08060000    0xFFFFFFFF
    Bits Should Be    ${FLASH_SR}    0x10000    0

A Store During BSY Keeps The First Store's Error
    Set Up The BlackPill
    Unlock The Flash
    Execute Command    sysbus WriteDoubleWord ${FLASH_CR} 0x201
    Execute Command    flash_controller FailNextProgram 0x80
    Execute Command    sysbus WriteDoubleWord 0x08060000 0x12345678
    Execute Command    sysbus WriteDoubleWord 0x08060004 0x12345678
    Bits Should Be    ${FLASH_SR}    0x80    0x80
    Word Should Be    0x08060000    0xFFFFFFFF
    Word Should Be    0x08060004    0x12345678

An Erase Set To Fail Erases Nothing When A Reset Cuts It Short
    [Documentation]    The armed reset fires halfway through the 1 s erase of sector 7, so an interrupted erase that ignored
    ...    the injected error would leave half the sector erased.
    Set Up The BlackPill
    Execute Command    flash_controller Fill 0x60000 0x20000 0x12345678
    Unlock The Flash
    Execute Command    flash_controller FailNextErase 0x10
    Execute Command    flash_controller ResetDuringNextErase 0.5
    # SER, sector 7, x32, then STRT.
    Execute Command    sysbus WriteDoubleWord ${FLASH_CR} 0x23A
    Execute Command    sysbus WriteDoubleWord ${FLASH_CR} 0x1023A
    Bits Should Be    ${FLASH_SR}    0x10000    0x10000
    # Only virtual time moves, past the armed reset at 0.5 s; the CPU is held so nothing else touches flash first.
    Execute Command    cpu IsHalted true
    Execute Command    emulation RunFor "0.6"
    Wait For Log Entry    reset during the erase of sector 7, which was set to fail: nothing erased    timeout=0
    ${left}=    Value Of    flash_controller CountNotErased 0x60000 0x20000
    Should Be Equal As Integers    ${left}    0x8000

The Monitor Helpers Refuse A Range Outside Flash
    Set Up The BlackPill
    Run Keyword And Expect Error    *outside the flash*    Execute Command    flash_controller Fill 0x7FFFC 0x40000000 0
    Run Keyword And Expect Error    *outside the flash*    Execute Command    flash_controller CountNotErased 0x80000 4
    Run Keyword And Expect Error    *sectors 0 to 7*    Execute Command    flash_controller EraseCount 8
    ${left}=    Value Of    flash_controller CountNotErased 0x7FFFC 4
    Should Be Equal As Integers    ${left}    0

A Locked Watchdog Write Changes Nothing It Reads Back
    Set Up The BlackPill
    Execute Command    sysbus WriteDoubleWord ${IWDG_PR} 6
    Execute Command    sysbus WriteDoubleWord ${IWDG_RLR} 100
    Word Should Be    ${IWDG_PR}    0
    Word Should Be    ${IWDG_RLR}    0xFFF
    Execute Command    sysbus WriteDoubleWord ${IWDG_KR} 0x5555
    Execute Command    sysbus WriteDoubleWord ${IWDG_PR} 6
    Execute Command    sysbus WriteDoubleWord ${IWDG_RLR} 100
    Word Should Be    ${IWDG_PR}    6
    Word Should Be    ${IWDG_RLR}    100

The PLL Locks Only With Its Input Running
    [Documentation]    The application's PLL set-up (HSE, M 25, N 192, P 2), but with HSEON left clear: no PLLRDY, and SW
    ...    cannot select the PLL. With the crystal on, the same steps give 96 MHz.
    Set Up The BlackPill
    Execute Command    sysbus WriteDoubleWord ${RCC_PLLCFGR} 0x00403019
    Execute Command    sysbus WriteDoubleWord ${RCC_CR} 0x01000081
    Bits Should Be    ${RCC_CR}    0x02000000    0
    Execute Command    sysbus WriteDoubleWord ${RCC_CFGR} 0x2
    Bits Should Be    ${RCC_CFGR}    0xC    0
    Clocks Should Be    16000000
    Execute Command    sysbus WriteDoubleWord ${RCC_CR} 0x01010081
    Bits Should Be    ${RCC_CR}    0x02000000    0x02000000
    Execute Command    sysbus WriteDoubleWord ${RCC_CFGR} 0x2
    Bits Should Be    ${RCC_CFGR}    0xC    0x8
    Clocks Should Be    96000000

An Update Event Loads A Preloaded ARR At Once
    [Documentation]    As esp_timer runs TIM3: 1 MHz ticks, ARR preload and one-pulse mode, each shot armed with a new ARR
    ...    and UG. On the chip UG loads the new ARR, so each shot lasts its own length; Renode's stock timer kept the
    ...    old one until the next overflow (#225). The first shot (10 ms) follows the reset value 0xFFFF, the second
    ...    (2 ms) the first shot's 9999. The CPU is held so that only the monitor touches TIM3.
    Set Up The BlackPill
    Execute Command    cpu IsHalted true
    Execute Command    sysbus WriteDoubleWord ${TIM3_PSC} 95
    Execute Command    sysbus WriteDoubleWord ${TIM3_CR1} 0x88
    Fire One Shot Of TIM3    9999    0.009    0.002
    Fire One Shot Of TIM3    1999    0.0015    0.001
