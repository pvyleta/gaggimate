// The simulator's clock. By itself it is the PC's. With GAGGIMATE_SIM_CLOCK_FD, a socket that the starting process hands
// over, it is a mocked one, which the tests move (fork/scripts/sim_tests/simtime.py):
//   - it stands still until the socket gets "run <us> <0|1>\n", and then runs for that long; with 1 it stops early, once a
//     WebSocket message has gone out. The answer is the time in us since the start.
//   - it moves only while the firmware waits, by exactly as long as it waits, so nothing takes as long as the PC needs for
//     it, and a slow PC sees the same run as a fast one.
//   - the time of day starts at 10:08 UTC on 2026-01-05.
#pragma once

#include <stdint.h>

// Microseconds since the start.
int64_t gm_sim_micros();

// delay(), for the main loop and for a task (sim_tasks.h).
void gm_sim_sleep_us(int64_t us);

// At the top of the main loop: with a mocked clock, serves the web server until the clock may move on.
void gm_sim_wait_for_go();

// A WebSocket message has gone out.
void gm_sim_message_sent();

bool gm_sim_clock_mocked();
