#include "sim_tasks.h"

#include "freertos/queue.h"
#include "sim_clock.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <list>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {
// Never destroyed: a task may still wait on them when main() returns.
std::mutex &lock() {
    static std::mutex *m = new std::mutex;
    return *m;
}
std::condition_variable &queued() {
    static std::condition_variable *c = new std::condition_variable;
    return *c;
}
std::set<std::string> &named() {
    static std::set<std::string> *names = new std::set<std::string>;
    return *names;
}
thread_local bool holding = false;
thread_local bool isTask = false;

// The mocked clock (sim_clock.h): it moves while the main loop sleeps, from one task's wake-up to the next. Each task runs
// until it waits again before the clock goes on, so tasks and main loop always take turns in the same order.
int64_t mockedNow = 0;
int awake = 0; // tasks that are not waiting
struct Waiting {
    int64_t until;
    const void *queue; // what it waits on, nullptr for a sleep
    bool woken = false;
};
std::list<Waiting *> &waiting() {
    static std::list<Waiting *> *w = new std::list<Waiting *>;
    return *w;
}
std::condition_variable &turn() {
    static std::condition_variable *c = new std::condition_variable;
    return *c;
}

void wake(Waiting &task) {
    if (task.woken)
        return;
    task.woken = true;
    awake++;
}

// A task waits, with the lock held.
void mockedTaskWait(int64_t us, const void *queue) {
    std::unique_lock<std::mutex> held(lock(), std::adopt_lock);
    Waiting self{mockedNow + us, queue};
    waiting().push_back(&self);
    awake--;
    turn().notify_all();
    turn().wait(held, [&self] { return self.woken; });
    waiting().remove(&self);
    held.release();
}

// The main loop waits: the clock moves.
void mockedMainWait(int64_t us) {
    const int64_t until = mockedNow + us;
    if (!holding) { // no task was started yet
        mockedNow = until;
        return;
    }
    std::unique_lock<std::mutex> held(lock(), std::adopt_lock);
    while (true) {
        turn().wait(held, [] { return awake == 0; });
        int64_t next = until;
        for (const Waiting *task : waiting())
            next = std::min(next, task->until);
        mockedNow = std::max(mockedNow, next);
        for (Waiting *task : waiting())
            if (task->until <= mockedNow)
                wake(*task);
        if (awake == 0)
            break;
        turn().notify_all();
    }
    held.release();
}
} // namespace

struct GmSimQueue {
    size_t length;
    size_t itemSize;
    std::deque<std::vector<uint8_t>> items;
};

void gm_sim_run_task(const char *name) { named().insert(name); }

bool gm_sim_start_task(const char *name, void (*fn)(void *), void *param) {
    if (named().count(name) == 0)
        return false;
    if (!holding) { // the main thread, which from now on holds the lock except while it sleeps
        lock().lock();
        holding = true;
    }
    awake++;
    std::thread([fn, param] {
        lock().lock();
        holding = isTask = true;
        fn(param);
        holding = false;
        awake--;
        turn().notify_all();
        lock().unlock();
    }).detach();
    return true;
}

int64_t gm_sim_real_micros(); // sim_clock.cpp

int64_t gm_sim_micros() {
    // A microsecond for each look at the clock, so that a loop that waits for a time to come sees it come.
    return gm_sim_clock_mocked() ? mockedNow++ : gm_sim_real_micros();
}

void gm_sim_sleep(uint32_t ms) { gm_sim_sleep_us(ms * int64_t{1000}); }

void gm_sim_sleep_us(int64_t us) {
    if (gm_sim_clock_mocked()) {
        if (isTask)
            mockedTaskWait(us, nullptr);
        else
            mockedMainWait(us);
        return;
    }
    const bool held = holding;
    if (held) {
        holding = false;
        lock().unlock();
    }
    std::this_thread::sleep_for(std::chrono::microseconds(us));
    if (held) {
        lock().lock();
        holding = true;
    }
}

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t itemSize) { return new GmSimQueue{length, itemSize, {}}; }

void vQueueDelete(QueueHandle_t queue) { delete queue; }

BaseType_t xQueueReset(QueueHandle_t queue) {
    queue->items.clear();
    return pdPASS;
}

BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t) {
    if (queue->items.size() >= queue->length)
        return pdFALSE;
    const auto *bytes = static_cast<const uint8_t *>(item);
    queue->items.emplace_back(bytes, bytes + queue->itemSize);
    queued().notify_all();
    for (Waiting *task : waiting())
        if (task->queue == queue)
            wake(*task);
    turn().notify_all();
    return pdTRUE;
}

// Only a task started above waits: the main loop never does.
BaseType_t xQueueReceive(QueueHandle_t queue, void *out, TickType_t wait) {
    if (queue->items.empty() && isTask && gm_sim_clock_mocked()) {
        mockedTaskWait(wait * int64_t{1000}, queue);
    } else if (queue->items.empty() && holding) {
        std::unique_lock<std::mutex> held(lock(), std::adopt_lock);
        queued().wait_for(held, std::chrono::milliseconds(wait), [queue] { return !queue->items.empty(); });
        held.release();
    }
    if (queue->items.empty())
        return pdFALSE;
    memcpy(out, queue->items.front().data(), queue->itemSize);
    queue->items.pop_front();
    return pdTRUE;
}
