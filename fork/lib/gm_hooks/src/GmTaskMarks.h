// The task watchdog's marks (gm_task_watchdog.h, faults-and-watchdog.md 5), as upstream's task loops make them. Only the
// STM32 build has the watchdog; in every other build a mark is nothing.
#ifndef GM_TASK_MARKS_H
#define GM_TASK_MARKS_H

#ifdef GM_PLATFORM_STM32

#include <atomic>
#include <gm_task_watchdog.h>

// Marks the calling task's slot alive; `task` is a name of task_watchdog::Task.
#define GM_TASK_ALIVE(task) gm_task_alive(task_watchdog::task)

// For a task that is watched only once someone names its slot: the switch inputs (T-83). A class derives from this and calls
// markWatched() on each pass.
class GmWatchedTask {
  public:
    // The slot the task marks from its next pass on; one that is not set is not watched. May be called while the task runs.
    void watchAs(task_watchdog::Task task) { _watchdogTask.store(task); }

  protected:
    void markWatched() {
        const uint8_t watched = _watchdogTask.load();
        if (watched != task_watchdog::TASK_COUNT)
            gm_task_alive(static_cast<task_watchdog::Task>(watched));
    }

  private:
    std::atomic<uint8_t> _watchdogTask{task_watchdog::TASK_COUNT}; // a task_watchdog::Task; TASK_COUNT: not watched
};

#else

#define GM_TASK_ALIVE(task) ((void)0)

// Empty, so that it takes no room in a class that derives from it.
class GmWatchedTask {
  protected:
    void markWatched() {}
};

#endif

#endif // GM_TASK_MARKS_H
