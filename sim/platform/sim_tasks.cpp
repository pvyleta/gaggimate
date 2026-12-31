#include "sim_tasks.h"

#include "freertos/queue.h"
#include "sim_clock.h"

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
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
    std::thread([fn, param] {
        lock().lock();
        holding = true;
        fn(param);
        holding = false;
        lock().unlock();
    }).detach();
    return true;
}

void gm_sim_sleep(uint32_t ms) {
    const bool held = holding;
    if (held) {
        holding = false;
        lock().unlock();
    }
    std::this_thread::sleep_for(gm_sim_wait(ms * 1000LL));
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
    return pdTRUE;
}

// Only a task started above waits: the main loop never does.
BaseType_t xQueueReceive(QueueHandle_t queue, void *out, TickType_t wait) {
    if (queue->items.empty() && holding) {
        std::unique_lock<std::mutex> held(lock(), std::adopt_lock);
        queued().wait_for(held, gm_sim_wait(wait * 1000LL), [queue] { return !queue->items.empty(); });
        held.release();
    }
    if (queue->items.empty())
        return pdFALSE;
    memcpy(out, queue->items.front().data(), queue->itemSize);
    queue->items.pop_front();
    return pdTRUE;
}
