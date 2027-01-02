#ifndef DISPLAY_LOG_TEXT_H
#define DISPLAY_LOG_TEXT_H

// The parts of the display's own log (DisplayLog) that need no hardware: test/fork/test_display_log runs them on the host.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <strings.h>

namespace gm {

// The place after `password:` or `password=` in a line (any case, blanks or a quote before the sign), or null.
inline char *findSecret(char *line) {
    static constexpr const char *WORDS[] = {"password", "passphrase"};
    for (char *at = line; *at != '\0'; ++at) {
        for (const char *word : WORDS) {
            const size_t length = strlen(word);
            if (strncasecmp(at, word, length) != 0)
                continue;
            char *sign = at + length;
            while (*sign == ' ' || *sign == '"')
                ++sign;
            if (*sign == ':' || *sign == '=')
                return sign + 1;
        }
    }
    return nullptr;
}

// Makes a line that vsnprintf() wrote to `line` fit to keep: what follows `password:` becomes ***, there is no '\r', and a
// line that was cut still ends. `formatted` is what vsnprintf() returned. Returns the length.
inline size_t cleanLogLine(char *line, size_t cap, int formatted) {
    if (formatted <= 0 || cap < 8)
        return 0;
    const bool cut = static_cast<size_t>(formatted) >= cap;
    if (char *secret = findSecret(line)) {
        static constexpr char MASK[] = " ***\n";
        const size_t at = static_cast<size_t>(secret - line);
        const size_t start = at + sizeof(MASK) <= cap ? at : cap - sizeof(MASK);
        memcpy(line + start, MASK, sizeof(MASK));
        return start + sizeof(MASK) - 1;
    }
    size_t length = 0;
    for (const char *from = line; *from != '\0'; ++from) {
        if (*from != '\r')
            line[length++] = *from;
    }
    if (cut && length > 0)
        line[length - 1] = '\n';
    line[length] = '\0';
    return length;
}

// The newest CAP bytes of the log, in memory that a restart leaves as it is and nothing clears at the start: after a crash it
// holds what was not saved yet. So it has no constructor, and valid() tells whether it holds text or, after a power-off, noise.
template <size_t CAP> struct KeptText {
    static constexpr uint32_t MAGIC = 0x474D4C31;
    uint32_t head;   // where the next byte goes
    uint32_t length; // bytes kept
    uint32_t check;
    char text[CAP];

    bool valid() const { return head < CAP && length <= CAP && check == checkOf(head, length); }

    void clear() { set(0, 0); }

    void append(const char *data, size_t count) {
        if (count > CAP) {
            data += count - CAP;
            count = CAP;
        }
        const size_t first = count < CAP - head ? count : CAP - head;
        memcpy(text + head, data, first);
        memcpy(text, data + first, count - first);
        set((head + count) % CAP, length + count < CAP ? length + count : CAP);
    }

    // Forgets all but the newest `count` bytes.
    void keepNewest(uint64_t count) {
        if (count < length)
            set(head, static_cast<uint32_t>(count));
    }

    // Calls use(const char *, size_t) with the text, oldest first, in one or two pieces.
    template <typename Use> void read(Use use) const {
        const size_t start = (head + CAP - length) % CAP;
        const size_t first = length < CAP - start ? length : CAP - start;
        if (first > 0)
            use(text + start, first);
        if (length > first)
            use(text, length - first);
    }

  private:
    static uint32_t checkOf(uint32_t head, uint32_t length) { return MAGIC ^ (head << 16) ^ length; }
    void set(uint32_t newHead, uint32_t newLength) {
        head = newHead;
        length = newLength;
        check = checkOf(newHead, newLength);
    }
};

// When the log is written to flash: once a minute, or after half a minute when much is waiting. Erasing flash stops both cores
// for some tens of milliseconds, so not while the pump runs or during an update, and not while the screen is touched, for up to 5
// minutes.
//
// Nor while the controller sends its report, every 10 s: more of it than the UART holds would come during an erase, and a message
// is lost (#660). After a cold start both boards count from the same moment, so a save on the minute would meet the report every
// time.
class LogSaveTimer {
  public:
#ifdef GM_DISPLAY_LOG_SAVE_MS
    static constexpr unsigned long INTERVAL_MS = GM_DISPLAY_LOG_SAVE_MS;
#else
    static constexpr unsigned long INTERVAL_MS = 60000;
#endif
    static constexpr unsigned long SOONEST_MS = INTERVAL_MS / 2;
    static constexpr unsigned long TOUCH_WAIT_MS = 5 * INTERVAL_MS;
    static constexpr unsigned long TOUCH_MS = 5000;
    static constexpr uint64_t MUCH_BYTES = 4096;
    // Since the controller's last log text: its report is over, the next one is not near, no reports come.
    static constexpr unsigned long REPORT_OVER_MS = 1000;
    static constexpr unsigned long REPORT_NEAR_MS = 5000;
    static constexpr unsigned long NO_REPORTS_MS = 11000;
    static constexpr unsigned long REPORT_WAIT_MS = 2 * INTERVAL_MS; // text that never pauses does not hold a save up for longer

    static bool isBetweenReports(unsigned long sinceReportMs) {
        return (sinceReportMs >= REPORT_OVER_MS && sinceReportMs < REPORT_NEAR_MS) || sinceReportMs >= NO_REPORTS_MS;
    }

    bool isDue(unsigned long now, uint64_t unsaved, bool busy, unsigned long sinceTouchMs, unsigned long sinceReportMs) const {
        const unsigned long waited = now - _savedAt;
        if (unsaved == 0 || busy || waited < (unsaved >= MUCH_BYTES ? SOONEST_MS : INTERVAL_MS))
            return false;
        if (!isBetweenReports(sinceReportMs) && waited < REPORT_WAIT_MS)
            return false;
        return sinceTouchMs >= TOUCH_MS || waited >= TOUCH_WAIT_MS;
    }
    void saved(unsigned long now) { _savedAt = now; }

  private:
    unsigned long _savedAt = 0;
};

// Finds a word in characters that come one at a time.
class WordWatch {
  public:
    explicit WordWatch(const char *word) : _word(word) {}
    // True with the word's last character. The word's first character must not come again in it.
    bool take(char c) {
        if (c != _word[_at])
            _at = 0;
        if (c == _word[_at])
            ++_at;
        if (_word[_at] != '\0')
            return false;
        _at = 0;
        return true;
    }

  private:
    const char *_word;
    size_t _at = 0;
};

} // namespace gm

#endif // DISPLAY_LOG_TEXT_H
