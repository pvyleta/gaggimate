// Measurement build only.
#include <Arduino.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <esp_private/wifi.h>
#include <esp_wifi.h>

namespace {
constexpr uint32_t MAGIC = 0x4D454D31;
RTC_NOINIT_ATTR uint32_t savedMagic;
RTC_NOINIT_ATTR uint32_t savedTx;
std::atomic<uint32_t> sent{0}, refused{0}, allocFailed{0}, allocFailedSize{0};
int txLimit = 32;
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
            Serial.printf("MEM t=%u tx=%d free=%u largest=%u min=%u minlargest=%u bootmin=%u sent=%u refused=%u failed=%u/%u\n",
                          now, txLimit, (unsigned)heap_caps_get_free_size(CAPS), largest, windowMin, windowLargest,
                          (unsigned)heap_caps_get_minimum_free_size(CAPS), sent.load(), refused.load(), allocFailed.load(),
                          allocFailedSize.load());
        }
        while (Serial.available()) {
            const int c = Serial.read();
            if (c == 'r') {
                windowMin = windowLargest = UINT32_MAX;
                sent = refused = allocFailed = 0;
                Serial.println("MEMRESET");
            } else if (c == 's') {
                stacks();
            } else if (c == '1' || c == '3') {
                savedMagic = MAGIC;
                savedTx = c == '1' ? 16 : 32;
                Serial.println("MEMRESTART");
                delay(100);
                esp_restart();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(3));
    }
}
} // namespace

void memProbeBegin() {
    if (savedMagic == MAGIC && (savedTx == 16 || savedTx == 32))
        txLimit = savedTx;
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
