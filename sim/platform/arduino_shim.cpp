// Global Arduino/ESP singletons + host timing implementation.
#include "Arduino.h"
#include "ESPmDNS.h"
#include "WiFi.h"
#include "sim_clock.h"
#include "sim_tasks.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <thread>
#include <unistd.h>

// Seed the host PRNG once at startup so esp_random() (and thus generated profile
// IDs etc.) differs every run — otherwise rand() repeats the same sequence and
// new profiles reuse old IDs, overwriting them. On device esp_random() is hardware.
namespace {
struct RngSeeder {
    RngSeeder() { srand(static_cast<unsigned>(time(nullptr) ^ (static_cast<long>(getpid()) << 16))); }
} g_rngSeeder;
} // namespace

HardwareSerial Serial;
EspClass ESP;
MDNSResponder MDNS;
WiFiClass WiFi;

static std::chrono::steady_clock::time_point g_start = std::chrono::steady_clock::now();

static double simSpeed() {
    static const double speed = [] {
        const char *text = getenv("GAGGIMATE_SIM_SPEED");
        const double asked = text != nullptr ? atof(text) : 1.0;
        return asked >= 1.0 && asked <= 50.0 ? asked : 1.0;
    }();
    return speed;
}

long long gm_sim_micros() {
    const std::chrono::duration<double, std::micro> passed = std::chrono::steady_clock::now() - g_start;
    return static_cast<long long>(passed.count() * simSpeed());
}

std::chrono::microseconds gm_sim_wait(long long us) {
    return std::chrono::microseconds(static_cast<long long>(static_cast<double>(us) / simSpeed()));
}

extern "C" {

unsigned long millis(void) { return (unsigned long)(gm_sim_micros() / 1000); }

unsigned long micros(void) { return (unsigned long)gm_sim_micros(); }

void delay(uint32_t ms) { gm_sim_sleep(ms); }
void delayMicroseconds(uint32_t us) { std::this_thread::sleep_for(gm_sim_wait(us)); }
void yield(void) { std::this_thread::yield(); }

int64_t esp_timer_get_time(void) { return (int64_t)gm_sim_micros(); }

} // extern "C"
