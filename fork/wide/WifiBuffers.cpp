#include <algorithm>
#include <esp_log.h>
#include <esp_wifi.h>

// Every frame that Wi-Fi sends is copied into a buffer of about 1.6 KB in internal RAM. Arduino's WiFi library allows 32 of
// them, so a page load with several connections can take 50 KB at once. Its limit is hard-coded, hence the linker's wrap
// (-Wl,--wrap=esp_wifi_init in fork/platformio.ini). A frame over the limit is refused, and TCP sends it again.
extern "C" esp_err_t __real_esp_wifi_init(const wifi_init_config_t *config);

extern "C" esp_err_t __wrap_esp_wifi_init(const wifi_init_config_t *config) {
    if (config == nullptr)
        return __real_esp_wifi_init(config);
    wifi_init_config_t limited = *config;
    limited.dynamic_tx_buf_num = std::min(limited.dynamic_tx_buf_num, GM_WIFI_TX_BUFFERS);
    ESP_LOGI("WifiBuffers", "Wi-Fi send buffers: at most %d", limited.dynamic_tx_buf_num);
    return __real_esp_wifi_init(&limited);
}
