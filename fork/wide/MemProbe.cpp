// Measurement build only.
#include <Arduino.h>
#include <atomic>
#include <esp_freertos_hooks.h>
#include <esp_heap_caps.h>
#include <esp_private/wifi.h>
#include <esp_wifi.h>

size_t mallocPsramFrom = 256;

namespace {
constexpr uint32_t MAGIC = 0x4D454D33;
RTC_NOINIT_ATTR uint32_t savedMagic;
RTC_NOINIT_ATTR uint32_t savedLimit;
std::atomic<uint32_t> sent{0}, refused{0}, allocFailed{0}, allocFailedSize{0};
constexpr int txLimit = 32;
constexpr uint32_t CAPS = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

const char *const TASKS[] = {"loopTask",
                             "async_tcp",
                             "wifi",
                             "tiT",
                             "sys_evt",
                             "arduino_events",
                             "esp_timer",
                             "Tmr Svc",
                             "btController",
                             "nimble_host",
                             "GaggiMateClient",
                             "GmDispatch",
                             "UartOta",
                             "DefaultUI::loop",
                             "UI::profiles",
                             "Controller::loopLogic",
                             "Settings::loop",
                             "ShotHistoryPlugin::loop",
                             "touch",
                             "mdns",
                             "ModTrial",
                             "CtrlSlots",
                             "ipc0",
                             "ipc1",
                             "IDLE",
                             "IDLE0",
                             "IDLE1",
                             "uart_event_task",
                             "memprobe"};

// Which task each core runs, sampled by the 1 ms tick interrupt.
struct Share {
    TaskHandle_t task;
    uint32_t ticks;
    char name[configMAX_TASK_NAME_LEN];
};
constexpr int SHARES = 40;
DRAM_ATTR Share shares[2][SHARES];
DRAM_ATTR volatile uint32_t total[2], sinceIdle[2], longestWithoutIdle[2];
DRAM_ATTR TaskHandle_t idleTask[2];

void IRAM_ATTR sample(int core) {
    const TaskHandle_t now = xTaskGetCurrentTaskHandleForCPU(core);
    total[core] = total[core] + 1;
    if (now == idleTask[core])
        sinceIdle[core] = 0;
    else {
        sinceIdle[core] = sinceIdle[core] + 1;
        if (sinceIdle[core] > longestWithoutIdle[core])
            longestWithoutIdle[core] = sinceIdle[core];
    }
    for (int i = 0; i < SHARES; i++) {
        Share &s = shares[core][i];
        if (s.task == nullptr) {
            const char *name = pcTaskGetName(now);
            for (int c = 0; c < configMAX_TASK_NAME_LEN; c++)
                s.name[c] = name[c];
            s.task = now;
        }
        if (s.task == now) {
            s.ticks++;
            return;
        }
    }
}
void IRAM_ATTR sample0() { sample(0); }
void IRAM_ATTR sample1() { sample(1); }

void printShares() {
    for (int core = 0; core < 2; core++) {
        Serial.printf("CPU %d total=%u longest=%u\n", core, (unsigned)total[core], (unsigned)longestWithoutIdle[core]);
        for (const Share &s : shares[core])
            if (s.task != nullptr && s.ticks > 0)
                Serial.printf("CPUTASK %d %u %s\n", core, (unsigned)s.ticks, s.name);
    }
    Serial.println("CPUEND");
}

// One TCP segment copied between the two memories; the 256 KB ring in PSRAM is larger than the 32 KB data cache.
void copySpeed() {
    constexpr size_t SEGMENT = 1440, RING = 256 * 1024, COUNT = 1000;
    auto *in = static_cast<uint8_t *>(heap_caps_malloc(SEGMENT * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    auto *ext = static_cast<uint8_t *>(heap_caps_malloc(RING, MALLOC_CAP_SPIRAM));
    if (in != nullptr && ext != nullptr) {
        uint32_t cycles[4];
        for (int kind = 0; kind < 4; kind++) {
            uint32_t least = UINT32_MAX;
            for (int round = 0; round < 5; round++) { // the least of five leaves out interruptions
                const uint32_t start = ESP.getCycleCount();
                for (size_t i = 0; i < COUNT; i++) {
                    uint8_t *e = ext + (i * SEGMENT) % (RING - 2 * SEGMENT) / 4 * 4;
                    uint8_t *e2 = ext + ((i + 60) * SEGMENT) % (RING - 2 * SEGMENT) / 4 * 4;
                    memcpy(kind == 0 || kind == 2 ? in : e, kind == 0 ? in + SEGMENT : kind == 1 ? in : e2, SEGMENT);
                }
                least = std::min(least, ESP.getCycleCount() - start);
                vTaskDelay(2);
            }
            cycles[kind] = least / COUNT;
        }
        Serial.printf("COPY cycles_per_segment in_in=%u in_ext=%u ext_in=%u ext_ext=%u\n", cycles[0], cycles[1], cycles[2],
                      cycles[3]);
    }
    free(in);
    free(ext);
}

void stacks() {
    for (const char *name : TASKS) {
        char shortName[configMAX_TASK_NAME_LEN];
        strlcpy(shortName, name, sizeof(shortName));
        if (TaskHandle_t h = xTaskGetHandle(shortName))
            Serial.printf("MEMSTACK %s %u\n", shortName, (unsigned)uxTaskGetStackHighWaterMark(h));
    }
    Serial.println("MEMSTACK end");
}

void probe(void *) {
    uint32_t windowMin = UINT32_MAX, windowLargest = UINT32_MAX, last = 0;
    for (;;) {
        windowMin = std::min<uint32_t>(windowMin, heap_caps_get_free_size(CAPS));
        const uint32_t now = millis();
        if (now - last >= 1000) {
            last = now;
            const uint32_t largest = heap_caps_get_largest_free_block(CAPS);
            windowLargest = std::min(windowLargest, largest);
            Serial.printf(
                "MEM t=%u limit=%u free=%u largest=%u min=%u minlargest=%u bootmin=%u sent=%u refused=%u failed=%u/%u\n", now,
                (unsigned)mallocPsramFrom, (unsigned)heap_caps_get_free_size(CAPS), largest, windowMin, windowLargest,
                (unsigned)heap_caps_get_minimum_free_size(CAPS), sent.load(), refused.load(), allocFailed.load(),
                allocFailedSize.load());
        }
        while (Serial.available()) {
            const int c = Serial.read();
            if (c == 'r') {
                windowMin = windowLargest = UINT32_MAX;
                sent = refused = allocFailed = 0;
                for (int core = 0; core < 2; core++) {
                    total[core] = longestWithoutIdle[core] = 0;
                    for (Share &s : shares[core])
                        s.ticks = 0;
                }
                Serial.println("MEMRESET");
            } else if (c == 's') {
                stacks();
            } else if (c == 'p') {
                printShares();
            } else if (c == 'b') {
                copySpeed();
            } else if (c >= '1' && c <= '4') {
                savedMagic = MAGIC;
                savedLimit = (c == '1' ? 256 : c == '2' ? 1024 : c == '3' ? 2048 : 4096);
                Serial.println("MEMRESTART");
                delay(100);
                esp_restart();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(3));
    }
}
} // namespace

void memProbeLimit() {
    if (savedMagic == MAGIC && savedLimit >= 256 && savedLimit <= 4096)
        mallocPsramFrom = savedLimit;
}

void memProbeBegin() {
    for (int core = 0; core < 2; core++)
        idleTask[core] = xTaskGetIdleTaskHandleForCPU(core);
    esp_register_freertos_tick_hook_for_cpu(sample0, 0);
    esp_register_freertos_tick_hook_for_cpu(sample1, 1);
    heap_caps_register_failed_alloc_callback([](size_t size, uint32_t caps, const char *) {
        if (caps & MALLOC_CAP_INTERNAL || !(caps & MALLOC_CAP_SPIRAM)) {
            allocFailed++;
            allocFailedSize = size;
        }
    });
    xTaskCreatePinnedToCore(probe, "memprobe", 4096, nullptr, 2, nullptr, 1);
}

extern "C" esp_err_t __real_esp_wifi_init(const wifi_init_config_t *config);
extern "C" esp_err_t __wrap_esp_wifi_init(const wifi_init_config_t *config) {
    if (config == nullptr)
        return __real_esp_wifi_init(config);
    wifi_init_config_t limited = *config;
    limited.dynamic_tx_buf_num = txLimit;
    return __real_esp_wifi_init(&limited);
}
extern "C" int __real_esp_wifi_internal_tx(wifi_interface_t ifx, void *buffer, uint16_t len);
extern "C" int __wrap_esp_wifi_internal_tx(wifi_interface_t ifx, void *buffer, uint16_t len) {
    const int result = __real_esp_wifi_internal_tx(ifx, buffer, len);
    (result == ESP_OK ? sent : refused)++;
    return result;
}
extern "C" esp_err_t __real_esp_wifi_internal_tx_by_ref(wifi_interface_t ifx, void *buffer, size_t len, void *netstackBuf);
extern "C" esp_err_t __wrap_esp_wifi_internal_tx_by_ref(wifi_interface_t ifx, void *buffer, size_t len, void *netstackBuf) {
    const esp_err_t result = __real_esp_wifi_internal_tx_by_ref(ifx, buffer, len, netstackBuf);
    (result == ESP_OK ? sent : refused)++;
    return result;
}
