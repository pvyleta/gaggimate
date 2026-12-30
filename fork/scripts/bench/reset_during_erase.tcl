# OpenOCD script (T-32, SQ-02 stage 3): wait until the STM32F411 erases flash sector SECTOR, then reset the chip in the
# middle of that erase with SYSRESETREQ, without halting the core. It watches FLASH_SR.BSY and FLASH_CR.SER/SNB over SWD.
# A stand-in for a power cut during an erase: the erase is cut off the same way and leaves the sector part-erased (RM0383
# 3.5), but the reset cause is "software", not "power-on". Gives up after TIMEOUT_S seconds.
#   openocd -s <openocd scripts> -f interface/stlink.cfg -c "transport select swd" -f target/stm32f4x.cfg \
#           -c "set SECTOR 6" -f fork/scripts/bench/reset_during_erase.tcl
if {![info exists SECTOR]} { set SECTOR 6 }
if {![info exists TIMEOUT_S]} { set TIMEOUT_S 120 }
if {![info exists DELAY_MS]} { set DELAY_MS 200 }
init
set t0 [ms]
set done 0
while {!$done && [expr {[ms] - $t0}] < $TIMEOUT_S * 1000} {
    if {[catch {
        set sr [lindex [read_memory 0x40023C0C 32 1] 0]
        set cr [lindex [read_memory 0x40023C10 32 1] 0]
    }]} {
        continue
    }
    if {($sr >> 16 & 1) && ($cr >> 1 & 1) && (($cr >> 3) & 0xF) == $SECTOR} {
        set seen [expr {[ms] - $t0}]
        # Let the erase run a little, so the sector is part-erased rather than untouched.
        sleep $DELAY_MS
        set sr2 [lindex [read_memory 0x40023C0C 32 1] 0]
        mww 0xE000ED0C 0x05FA0004
        echo [format "erase of sector %d seen at %d ms (FLASH_CR 0x%08x); reset %d ms later, BSY then %d" \
            $SECTOR $seen $cr $DELAY_MS [expr {$sr2 >> 16 & 1}]]
        set done 1
    }
}
if {!$done} { echo "no erase of sector $SECTOR within $TIMEOUT_S s" }
shutdown
