# OpenOCD script: watch the Gaggiuino PCB v3's four load outputs over SWD without halting the core, and print every
# change for 45 s (DURATION_S). PA15 heater (J9 SSR1), PA8 SSR2, PA1 pump, PC13 valve; all switch on when high. "mode" is the pin's
# MODER field: 1 = output (driven by the firmware or the fail-safe), 0 = input and 2 = alternate (reset state; PA15 resets
# to JTDI). A pin that drops to 0 while still mode 1 was driven off by the firmware, not by a reset.
#
# Set RESET_FIRST to 1 to restart the controller (`reset run`) before watching, as the T-20 bench check did. Set DURATION_S to
# watch longer than 45 s (T-32 watched whole updates and trials).
#   openocd -s <openocd scripts> -f interface/stlink.cfg -c "transport select swd" -f target/stm32f4x.cfg \
#           -c "set RESET_FIRST 0" -f fork/scripts/bench/outputs_poll.tcl
if {![info exists RESET_FIRST]} { set RESET_FIRST 0 }
if {![info exists DURATION_S]} { set DURATION_S 45 }
init
if {$RESET_FIRST} {
    reset run
    echo "controller reset"
}
set prev ""
set t0 [ms]
set n 0
while {[expr {[ms] - $t0}] < $DURATION_S * 1000} {
    if {[catch {
        set oa [lindex [read_memory 0x40020014 32 1] 0]
        set ma [lindex [read_memory 0x40020000 32 1] 0]
        set oc [lindex [read_memory 0x40020814 32 1] 0]
        set mc [lindex [read_memory 0x40020800 32 1] 0]
    } err]} {
        set cur "read failed"
    } else {
        set cur [format "heater=%d(mode %d) ssr2=%d(mode %d) pump=%d(mode %d) valve=%d(mode %d)" \
            [expr {($oa >> 15) & 1}] [expr {($ma >> 30) & 3}] \
            [expr {($oa >> 8) & 1}] [expr {($ma >> 16) & 3}] \
            [expr {($oa >> 1) & 1}] [expr {($ma >> 2) & 3}] \
            [expr {($oc >> 13) & 1}] [expr {($mc >> 26) & 3}]]
    }
    incr n
    if {$cur ne $prev} {
        echo [format "%6d ms  %s" [expr {[ms] - $t0}] $cur]
        set prev $cur
    }
    sleep 5
}
echo "samples: $n"
shutdown
