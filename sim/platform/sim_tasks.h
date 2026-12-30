// The simulator's few real tasks. xTaskCreate* start nothing (freertos/task.h) unless sim/main.cpp names the task here.
// Such a task runs on a thread of its own, but never at the same time as the main loop: one lock passes between them, given
// up only while a task or the main loop sleeps or waits on a queue. So the firmware needs no more locking than it has.
#pragma once

#include <stdint.h>

// Let the task of this name run. Call before the firmware creates it.
void gm_sim_run_task(const char *name);
// Start the task if it was named; false if it was not, and nothing runs.
bool gm_sim_start_task(const char *name, void (*fn)(void *), void *param);
// delay(): sleeps, with the lock given up if this thread holds it.
void gm_sim_sleep(uint32_t ms);
