#ifdef GM_BENCH_MEM
#include "BenchMem.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <WiFi.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <esp_private/wifi.h>
#include <esp_wifi.h>

size_t benchMallocFrom = 256;

namespace {
struct Setting {
    char name;
    size_t limit;
    bool staticBuffers;
};
constexpr Setting SETTINGS[] = {{'A', 256, false}, {'B', 256, true}, {'C', 1024, true}, {'D', 1024, false}};

// Holds for one start: any other restart, a crash or a power cut brings the display back on A, which is master's.
constexpr uint32_t MAGIC = 0x424D3432;
RTC_NOINIT_ATTR uint32_t savedMagic;
RTC_NOINIT_ATTR uint32_t savedSetting;

const Setting *setting = &SETTINGS[0];
std::atomic<uint32_t> sent{0}, refused{0}, failed{0}, failedSize{0};
std::atomic<uint32_t> lowestFree{UINT32_MAX}, lowestLargest{UINT32_MAX};
std::atomic<uint32_t> restartAt{0};
constexpr uint32_t WIFI_LIMIT_MS = 60000;
int staticTx = -1, dynamicTx = -1, cacheTx = -1, staticRx = -1, dynamicRx = -1;
constexpr uint32_t CAPS = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

void probe(void *) {
    uint32_t turn = 0;
    uint32_t lastUp = millis();
    for (;;) {
        const uint32_t now = heap_caps_get_free_size(CAPS);
        if (now < lowestFree)
            lowestFree = now;
        if (++turn % 10 == 0) { // walks the heap under its lock, so not every time
            const uint32_t largest = heap_caps_get_largest_free_block(CAPS);
            if (largest < lowestLargest)
                lowestLargest = largest;
        }
        const uint32_t at = restartAt;
        if (at != 0 && static_cast<int32_t>(millis() - at) >= 0)
            esp_restart();
        if (setting != &SETTINGS[0] && turn % 100 == 0) {
            if (WiFi.isConnected())
                lastUp = millis();
            else if (millis() - lastUp > WIFI_LIMIT_MS)
                esp_restart(); // back on A
        }
        vTaskDelay(pdMS_TO_TICKS(3));
    }
}

void report(AsyncWebServerRequest *request) {
    char text[640];
    snprintf(text, sizeof(text),
             "{\"setting\":\"%c\",\"limit\":%u,\"static\":%s,\"uptime_ms\":%lu,\"reset_reason\":%d,\"free\":%u,\"largest\":%u,"
             "\"lowest_free\":%u,\"lowest_largest\":%u,\"boot_lowest_free\":%u,\"sent\":%u,\"refused\":%u,"
             "\"failed_allocs\":%u,\"failed_size\":%u,\"static_tx\":%d,\"dynamic_tx\":%d,\"cache_tx\":%d,\"static_rx\":%d,"
             "\"dynamic_rx\":%d,\"rssi\":%d,\"channel\":%d}",
             setting->name, static_cast<unsigned>(benchMallocFrom), setting->staticBuffers ? "true" : "false", millis(),
             static_cast<int>(esp_reset_reason()), static_cast<unsigned>(heap_caps_get_free_size(CAPS)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(CAPS)), static_cast<unsigned>(lowestFree.load()),
             static_cast<unsigned>(lowestLargest.load()), static_cast<unsigned>(heap_caps_get_minimum_free_size(CAPS)),
             static_cast<unsigned>(sent.load()), static_cast<unsigned>(refused.load()), static_cast<unsigned>(failed.load()),
             static_cast<unsigned>(failedSize.load()), staticTx, dynamicTx, cacheTx, staticRx, dynamicRx,
             static_cast<int>(WiFi.RSSI()), static_cast<int>(WiFi.channel()));
    request->send(200, "application/json", text);
}
} // namespace

void benchMemStart() {
    if (esp_reset_reason() == ESP_RST_SW && savedMagic == MAGIC && savedSetting < sizeof(SETTINGS) / sizeof(SETTINGS[0]))
        setting = &SETTINGS[savedSetting];
    savedMagic = 0;
    benchMallocFrom = setting->limit;
    heap_caps_malloc_extmem_enable(benchMallocFrom);
    WiFi.useStaticBuffers(setting->staticBuffers); // read when Wi-Fi starts
    heap_caps_register_failed_alloc_callback([](size_t size, uint32_t caps, const char *) {
        if (caps & MALLOC_CAP_INTERNAL || !(caps & MALLOC_CAP_SPIRAM)) {
            failed++;
            failedSize = size;
        }
    });
    xTaskCreatePinnedToCore(probe, "benchmem", 3072, nullptr, 2, nullptr, 1);
}

void benchMemRoutes(AsyncWebServer &server) {
    server.on("/api/bench/reset", HTTP_POST, [](AsyncWebServerRequest *request) {
        lowestFree = lowestLargest = UINT32_MAX;
        sent = refused = failed = failedSize = 0;
        request->send(200, "text/plain", "ok");
    });
    server.on("/api/bench/set", HTTP_POST, [](AsyncWebServerRequest *request) {
        const String wanted = request->arg("s");
        for (uint32_t i = 0; i < sizeof(SETTINGS) / sizeof(SETTINGS[0]); i++) {
            if (wanted.length() == 1 && wanted[0] == SETTINGS[i].name) {
                savedMagic = MAGIC;
                savedSetting = i;
                restartAt = millis() + 1500; // after the reply has gone out
                request->send(200, "text/plain", "restarting");
                return;
            }
        }
        request->send(400, "text/plain", "s is A, B, C or D");
    });
    server.on("/api/bench", HTTP_GET, report);
}

extern "C" esp_err_t __real_esp_wifi_init(const wifi_init_config_t *config);
extern "C" esp_err_t __wrap_esp_wifi_init(const wifi_init_config_t *config) {
    if (config != nullptr) {
        staticTx = config->static_tx_buf_num;
        dynamicTx = config->dynamic_tx_buf_num;
        cacheTx = config->cache_tx_buf_num;
        staticRx = config->static_rx_buf_num;
        dynamicRx = config->dynamic_rx_buf_num;
    }
    return __real_esp_wifi_init(config);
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
#endif
