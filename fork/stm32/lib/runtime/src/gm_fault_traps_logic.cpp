// The out-of-line part of gm_fault_traps_logic.h: the diagnostics' scan of a stack. Everything else there is constexpr, so that
// the traps' set-up and the static_asserts can use it at compile time, and stays in the header.
#include "gm_fault_traps_logic.h"

namespace gm_fault_traps {

uint32_t untouchedBytes(const volatile uint8_t *low, uint32_t bytes, uint8_t fill) {
    uint32_t n = 0;
    while (n < bytes && low[n] == fill)
        ++n;
    return n;
}

} // namespace gm_fault_traps
