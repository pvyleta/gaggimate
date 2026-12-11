#ifndef ADS_ADC_H
#define ADS_ADC_H

#include "AdcSchedule.h"
#include "SharedI2CBus.h"
#include <ADS1X15.h>
#include <Arduino.h>
#include <array>
#include <esp_timer.h>
#ifdef GM_PLATFORM_STM32
// The I2C bus recovery here and the stale-pressure guard in PressureSensor and DimmedPump (T-72). Included in this header,
// not in the .cpp files, so that no line of theirs moves before an ESP_LOGx call, which embeds __LINE__: the stock
// controller image stays identical to the pull request's base (CI checks).
#include <gm_pressure_guard.h>
#endif

// Single-shot conversions (about 1.1 ms each), serviced by a microsecond timer.
// Rates are configured per channel; zero disables a channel.
constexpr uint32_t ADC_I2C_CLOCK_HZ = 400000;
constexpr uint32_t ADC_CONVERSION_WAIT_US = 1400;

// Chip selection. The default is the 16-bit ADS1115 that GaggiMate boards carry. Build with
// -DGM_ADC_ADS1015 for the 12-bit ADS1015, the part the Gaggiuino PCB v3 was designed around.
// Both use address 0x48 and the same registers; they differ in result scale and data-rate codes.
#ifdef GM_ADC_ADS1015
using AdsChip = ADS1015;
#define GM_ADC_CHIP_NAME "ADS1015"
// The library shifts the 16-bit result register right by 4, so +/-6.144 V full scale is 2047 counts.
constexpr float ADC_STEP = 6.144f / 2047.0f;
// Code 3 is 920 SPS (about 1.09 ms), the closest ADS1015 setting to the ADS1115's 860 SPS,
// so it finishes inside ADC_CONVERSION_WAIT_US like the ADS1115 does. Code 7 would be 3300 SPS.
constexpr uint8_t ADC_DATA_RATE_CODE = 3;
#else
using AdsChip = ADS1115;
#define GM_ADC_CHIP_NAME "ADS1115"
constexpr float ADC_STEP = 6.144f / 32767.0f;
// Code 7 is the ADS1115 maximum: 860 SPS (about 1.16 ms per conversion).
constexpr uint8_t ADC_DATA_RATE_CODE = 7;
#endif

using ads_callback_t = std::function<void(uint8_t, int)>;
using AdcRates = std::array<uint16_t, 4>;

class ADSAdc {
  public:
    ADSAdc(uint8_t sda_pin, uint8_t scl_pin, AdcRates rates = {500, 0, 0, 0}, SemaphoreHandle_t sharedBusMutex = nullptr);
    ~ADSAdc() = default;

    void setup();
    void loop();
    int getValue(uint8_t channel = 0) const { return _value[channel]; };
    void setScale(float pressure_scale);
    void registerCallback(ads_callback_t callback);
    uint16_t sampleRate(uint8_t channel) const { return channel < 4 ? _rates[channel] : 0; }
    bool consumeAverage(uint8_t channel, float &average, uint16_t &count, int &minimum, int &maximum);

  private:
    SemaphoreHandle_t _sharedBusMutex;
    uint8_t _sda_pin;
    uint8_t _scl_pin;
    AdcRates _rates;
    uint8_t _currentChannel = 0;
    int _value[4] = {0, 0, 0, 0};
    AdsChip *ads = nullptr;
    ads_callback_t _callback;
    xTaskHandle taskHandle;
    esp_timer_handle_t _timer = nullptr;
    AdcSchedule _schedule;
    int64_t _conversionStarted = 0;
    bool _pending = false;
    struct Window {
        int64_t sum = 0;
        uint16_t count = 0;
        int minimum = 32767;
        int maximum = -32768;
    };
    Window _windows[4];
    portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
    uint32_t _counts[4] = {};
    uint32_t _errors = 0;
    uint32_t _late = 0;
    int64_t _reportAt = 0;
    static void onTick(void *arg);

    const char *LOG_TAG = "ADSAdc";
    [[noreturn]] static void loopTask(void *arg); // the definition is [[noreturn]]; GCC 12 wants the first declaration to say so
#ifdef GM_PLATFORM_STM32
    // What loop() did to the bus in one step, from the counters it keeps (checkBus()).
    struct StepMarks {
        uint32_t errors;
        uint32_t samples;
        int64_t reportAt;
    };
    StepMarks stepMarks() const { return {_errors, _counts[0] + _counts[1] + _counts[2] + _counts[3], _reportAt}; }
    void checkBus(const StepMarks &before);
#endif
};

#endif // ADS_ADC_H
