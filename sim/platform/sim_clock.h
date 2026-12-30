// The simulator's clock: the PC's, or GAGGIMATE_SIM_SPEED times as fast (1 to 50). The firmware's timers, its waits and
// the mock machine all go by it, so a test of 60 s takes 60 s / speed. The tests read the same clock
// (fork/scripts/sim_tests/simtime.py).
#pragma once

#include <chrono>

// Microseconds since the start.
long long gm_sim_micros();

// How long the PC sleeps for a wait of `us` on the simulator's clock.
std::chrono::microseconds gm_sim_wait(long long us);
