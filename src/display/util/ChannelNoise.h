#ifndef CHANNELNOISE_H
#define CHANNELNOISE_H

#include "ApChannel.h"

#ifdef CONFIG_IDF_TARGET_ESP32S3
#include <Arduino.h>
#include <esp_wifi.h>
#include <soc/soc.h>

// In the chip's radio library (libphy) but not in its documentation. Measures the noise anew, for at most 10 ms. What it
// returns is clamped to -98..-88 dBm, so channelNoise() reads the register behind it instead.
extern "C" int16_t ram_check_noise_floor(void);

// The noise on a channel in dBm; takes about 100 ms and puts the radio back on its channel. The documented value, rx_ctrl's
// noise_floor, stayed at -95 to -97 dBm next to a loud source, and comes only with a received frame.
inline int channelNoise(uint8_t channel) {
    constexpr uint32_t NOISE_REGISTER = 0x6001C050; // bits 0 to 9: quarter dBm above -256 dBm
    constexpr int READINGS = 5;
    const auto ignore = [](void *, wifi_promiscuous_pkt_type_t) {};
    esp_wifi_set_promiscuous_rx_cb(ignore);
    uint8_t before = 0;
    wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
    esp_wifi_get_channel(&before, &second);
    esp_wifi_set_promiscuous(true); // keeps the receiver on while there is no connection
    int result = ApChannel::UNKNOWN;
    if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) == ESP_OK) {
        delay(50);
        int readings[READINGS];
        for (int &reading : readings) {
            ram_check_noise_floor();
            reading = (static_cast<int>(REG_READ(NOISE_REGISTER) & 0x3FF) - 1024) / 4;
            delay(2);
        }
        std::sort(readings, readings + READINGS);
        result = readings[READINGS / 2];
        // WiFi.softAP() would not do it: it leaves the radio alone when its settings are the same as before.
        if (before != 0)
            esp_wifi_set_channel(before, second);
    }
    esp_wifi_set_promiscuous(false);
    return result;
}
#else
inline int channelNoise(uint8_t) { return ApChannel::UNKNOWN; }
#endif

#endif // CHANNELNOISE_H
