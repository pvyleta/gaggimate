// Global Arduino/ESP singletons + host timing implementation.
#include "Arduino.h"
#include "ESPmDNS.h"
#include "WiFi.h"
#include "sim_clock.h"
#include "sim_tasks.h"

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

extern "C" {

unsigned long millis(void) { return (unsigned long)(gm_sim_micros() / 1000); }

unsigned long micros(void) { return (unsigned long)gm_sim_micros(); }

void delay(uint32_t ms) { gm_sim_sleep(ms); }
void delayMicroseconds(uint32_t us) { gm_sim_sleep_us(us); }
void yield(void) { std::this_thread::yield(); }

int64_t esp_timer_get_time(void) { return gm_sim_micros(); }

} // extern "C"
