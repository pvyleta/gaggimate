#pragma once
// Host stand-in for fork/stm32/lib/compat/src/gm_mutex.h: this suite compiles HeaterCoordinator.h as the STM32 build does.
#include <mutex>

namespace gm {
using Mutex = std::mutex;
}
