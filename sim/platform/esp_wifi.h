// Host shim for the part of ESP-IDF's esp_wifi.h that the display firmware uses in the simulator.
#pragma once

#include "WiFi.h"
#include "esp_err.h"

typedef enum { WIFI_SECOND_CHAN_NONE = 0 } wifi_second_chan_t;

inline esp_err_t esp_wifi_set_channel(uint8_t channel, wifi_second_chan_t) {
    WiFi.simSetChannel(channel);
    return ESP_OK;
}
