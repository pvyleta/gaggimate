#include "sim_clock.h"

#include "ESPAsyncWebServer.h"

#include <SDL.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <poll.h>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
constexpr int64_t MOCKED_EPOCH_S = 1767607680; // 2026-01-05 10:08:00 UTC

const std::chrono::steady_clock::time_point g_start = std::chrono::steady_clock::now();

int64_t g_goUntil = 0;
bool g_stopAtMessage = false;
bool g_answerDue = false;
bool g_sentWhileStill = false; // a message, since the last answer

int clockFd() {
    static const int fd = [] {
        const char *text = getenv("GAGGIMATE_SIM_CLOCK_FD");
        return text != nullptr ? atoi(text) : -1;
    }();
    return fd;
}

// One command, or the end of the simulator when the tests are gone.
void readCommand() {
    static std::string pending;
    char bytes[64];
    const ssize_t length = read(clockFd(), bytes, sizeof(bytes));
    if (length <= 0)
        _exit(0);
    pending.append(bytes, static_cast<size_t>(length));
    const size_t end = pending.find('\n');
    if (end == std::string::npos)
        return;
    long long us = 0;
    int stop = 0;
    if (sscanf(pending.c_str(), "run %lld %d", &us, &stop) != 2 || us < 0) {
        fprintf(stderr, "[sim-clock] not a command: %s\n", pending.c_str());
        _exit(2);
    }
    pending.erase(0, end + 1);
    g_stopAtMessage = stop != 0;
    g_goUntil = g_stopAtMessage && g_sentWhileStill ? 0 : gm_sim_micros() + us;
    g_answerDue = true;
}
} // namespace

bool gm_sim_clock_mocked() { return clockFd() >= 0; }

int64_t gm_sim_real_micros() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - g_start).count();
}

void gm_sim_message_sent() {
    g_sentWhileStill = true;
    if (g_stopAtMessage)
        g_goUntil = 0;
}

void gm_sim_wait_for_go() {
    if (!gm_sim_clock_mocked())
        return;
    while (gm_sim_micros() >= g_goUntil) {
        if (g_answerDue) {
            g_answerDue = false;
            g_sentWhileStill = false;
            const std::string now = std::to_string(gm_sim_micros()) + "\n";
            if (write(clockFd(), now.data(), now.size()) < 0)
                _exit(0);
        }
        std::vector<pollfd> fds{{clockFd(), POLLIN, 0}};
        gm_web_poll_fds(fds);
        if (poll(fds.data(), fds.size(), 500) <= 0) {
            SDL_PumpEvents();
            if (SDL_HasEvent(SDL_QUIT)) // a signal to stop: the main loop, which would see it, stands still
                exit(0);
            continue;
        }
        gm_web_pump(); // before the command: what a test sent before it is there when the clock moves
        if (fds[0].revents != 0)
            readCommand();
    }
}

// In place of the C library's, for this program alone.
extern "C" time_t time(time_t *out) noexcept {
    timespec now{};
    if (gm_sim_clock_mocked())
        now.tv_sec = static_cast<time_t>(MOCKED_EPOCH_S + gm_sim_micros() / 1000000);
    else
        clock_gettime(CLOCK_REALTIME, &now);
    if (out != nullptr)
        *out = now.tv_sec;
    return now.tv_sec;
}
