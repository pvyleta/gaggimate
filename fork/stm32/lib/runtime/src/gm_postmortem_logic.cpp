// The out-of-line parts of gm_postmortem_logic.h: the record's checksum and its updates, the names and the report lines. Pure,
// like the header: the post-mortem (gm_postmortem.cpp), the fail-safe stop (gm_failsafe.cpp) and test/fork/test_postmortem_logic
// compile the same code.
#include "gm_postmortem_logic.h"

namespace gm_postmortem {

uint32_t checksum(const volatile uint32_t *w) {
    uint32_t hash = 2166136261u;
    for (uint8_t i = 0; i < CHECK; ++i) {
        uint32_t value = w[i];
        for (uint8_t byte = 0; byte < 4; ++byte) {
            hash ^= value & 0xFFu;
            hash *= 16777619u;
            value >>= 8;
        }
    }
    return hash;
}

void clear(volatile uint32_t *w) {
    for (uint8_t i = 0; i < WORDS; ++i)
        w[i] = 0;
}

void record(volatile uint32_t *w, const Stop &s) {
    const bool unseen = valid(w) && w[SEEN] == 0;
    const uint32_t stops = !unseen ? 1u : (w[STOPS] == UINT32_MAX ? UINT32_MAX : w[STOPS] + 1u);
    w[MAGIC] = 0; // not a record until the last write
    w[REASON] = s.reason;
    w[DETAIL] = s.detail;
    w[IPSR] = s.ipsr;
    w[PC] = s.pc;
    w[LR] = s.lr;
    w[CFSR] = s.cfsr;
    w[HFSR] = s.hfsr;
    w[MMFAR] = s.mmfar;
    w[BFAR] = s.bfar;
    w[NAME0] = s.name0;
    w[NAME1] = s.name1;
    w[UPTIME_MS] = s.uptimeMs;
    w[STOPS] = stops;
    w[BOOTS] = 0;
    w[SEEN] = 0;
    w[MAGIC] = MAGIC_VALUE;
    w[CHECK] = checksum(w);
}

bool onBoot(volatile uint32_t *w) {
    if (!valid(w) || w[SEEN] != 0) {
        clear(w);
        return false;
    }
    if (w[BOOTS] != UINT32_MAX)
        w[BOOTS] = w[BOOTS] + 1u;
    w[CHECK] = checksum(w);
    return true;
}

void markSeen(volatile uint32_t *w) {
    if (!valid(w) || w[SEEN] != 0)
        return;
    w[SEEN] = 1;
    w[CHECK] = checksum(w);
}

void packName(const volatile char *name, uint32_t &w0, uint32_t &w1) {
    w0 = 0;
    w1 = 0;
    for (uint8_t i = 0; i < 8; ++i) {
        // cppcheck-suppress arrayIndexOutOfBounds ; "msp" has 4 bytes, but its NUL ends the loop at i = 3
        const uint8_t c = static_cast<uint8_t>(name[i]);
        if (c == 0)
            break;
        (i < 4 ? w0 : w1) |= static_cast<uint32_t>(c) << (8u * (i % 4u));
    }
}

void unpackName(uint32_t w0, uint32_t w1, char (&out)[9]) {
    uint8_t n = 0;
    for (uint8_t i = 0; i < 8; ++i) {
        const uint8_t c = static_cast<uint8_t>(((i < 4 ? w0 : w1) >> (8u * (i % 4u))) & 0xFFu);
        if (c == 0)
            break;
        out[n++] = (c > ' ' && c < 0x7f) ? static_cast<char>(c) : '_';
    }
    out[n] = '\0';
}

const char *reasonName(uint32_t reason) {
    switch (reason) {
    case GM_FAULT_ASSERT:
        return "assert";
    case GM_FAULT_MALLOC:
        return "malloc";
    case GM_FAULT_STACK_OVERFLOW:
        return "stack-overflow";
    case GM_FAULT_HARD:
        return "hardfault";
    case GM_FAULT_BUS:
        return "busfault";
    case GM_FAULT_USAGE:
        return "usagefault";
    case GM_FAULT_MEMMANAGE:
        return "memmanage";
    case GM_FAULT_NMI:
        return "nmi";
    case GM_FAULT_ERROR_HANDLER:
        return "error-handler";
    case GM_FAULT_EXIT:
        return "exit";
    case GM_FAULT_TASK_STALL:
        return "task-stall";
    case GM_FAULT_UNUSED_VECTOR:
        return "unused-vector";
    default:
        return "unknown";
    }
}

const char *stalledTaskName(uint32_t task) {
    static constexpr const char *labels[] = {"loop", "heater", "tc", "adc", "pump", "brew", "steam"};
    return task < task_watchdog::TASK_COUNT ? labels[task] : "supervisor"; // TASK_COUNT: the supervisor was not created
}

Line &hex(Line &line, uint32_t value) {
    line.str("0x");
    for (int shift = 28; shift >= 0; shift -= 4)
        line.chr("0123456789abcdef"[(value >> shift) & 0xFu]);
    return line;
}

void formatLine(Line &line, uint8_t index, uint32_t nowMs, uint32_t resetFlags, const volatile uint32_t *record) {
    const bool stopped = record != nullptr;
    line.clear();
    line.chr('[').u32(nowMs).str(index == 0 || !stopped ? "][I][boot]" : "][E][boot]");
    if (index == 0) {
        static constexpr struct {
            uint32_t bit;
            const char *name;
        } flags[] = {{RESET_IWDG, "iwdg"},
                     {RESET_WWDG, "wwdg"},
                     {RESET_SOFTWARE, "software"},
                     {RESET_LOW_POWER, "lowpower"},
                     {RESET_POR, "por"},
                     {RESET_BOR, "bor"},
                     {RESET_PIN, "pin"}};
        line.str(" reset=");
        bool any = false;
        for (const auto &flag : flags) {
            if ((resetFlags & flag.bit) == 0)
                continue;
            if (any)
                line.chr(',');
            line.str(flag.name);
            any = true;
        }
        if (!any)
            line.str("none");
        hexField(line, "csr", resetFlags);
        return;
    }
    if (!stopped) {
        line.str(" stop=none");
        return;
    }
    const uint32_t reason = record[REASON];
    if (index == 1) {
        line.str(" stop=").str(reasonName(reason));
        line.field("code", reason).field("count", record[STOPS]).field("boots", record[BOOTS]);
        line.field("upms", record[UPTIME_MS]).field("ipsr", record[IPSR]);
        if (reason == GM_FAULT_TASK_STALL) {
            line.str(" task=").str(stalledTaskName(record[DETAIL]));
        } else if (reason == GM_FAULT_STACK_OVERFLOW) {
            char name[9];
            unpackName(record[NAME0], record[NAME1], name);
            line.str(" name=").str(name);
        } else if (isException(reason) && record[NAME0] != 0) {
            char name[9];
            unpackName(record[NAME0], record[NAME1], name);
            line.str(" guard=").str(name); // the stack whose guard the fault hit
        }
        if (!isException(reason))
            hexField(line, "at", record[PC]);
        return;
    }
    hexField(line, "pc", record[PC]);
    hexField(line, "lr", record[LR]);
    hexField(line, "exc", record[DETAIL]);
    hexField(line, "cfsr", record[CFSR]);
    hexField(line, "hfsr", record[HFSR]);
    hexField(line, "mmfar", record[MMFAR]);
    hexField(line, "bfar", record[BFAR]);
}

bool Pacer::poll(bool hostOpen, uint8_t lines) {
    if (!hostOpen) {
        _open = false;
        return false;
    }
    if (!_open) {
        _open = true;
        _next = 0; // a terminal has just opened the port: start again
    }
    return _next < lines;
}

} // namespace gm_postmortem
