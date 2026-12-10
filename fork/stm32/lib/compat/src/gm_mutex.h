#pragma once
// STM32 port: a mutex on a FreeRTOS mutex. arm-none-eabi's libstdc++ has no gthreads, so its <mutex> has no std::mutex, and
// adding one to namespace std is undefined behaviour. std::lock_guard takes any type with lock() and unlock(), so code that
// needs a mutex on both chips names the type through an alias (HeaterCoordinator.h).
//
// Construct it only once the scheduler runs.
#include <STM32FreeRTOS.h>
#include <semphr.h>

namespace gm {
class Mutex {
  public:
    Mutex() : _handle(xSemaphoreCreateMutex()) {}
    ~Mutex() { vSemaphoreDelete(_handle); }
    Mutex(const Mutex &) = delete;
    Mutex &operator=(const Mutex &) = delete;
    void lock() { xSemaphoreTake(_handle, portMAX_DELAY); }
    bool try_lock() { return xSemaphoreTake(_handle, 0) == pdTRUE; }
    void unlock() { xSemaphoreGive(_handle); }

  private:
    SemaphoreHandle_t _handle;
};
} // namespace gm
