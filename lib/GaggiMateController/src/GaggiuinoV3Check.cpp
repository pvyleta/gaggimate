#include "GaggiuinoV3Check.h"

#ifdef GAGGIUINO_V3

#include "BoardCheck.h"
#include "peripherals/ADSAdc.h"
#include <ADS1X15.h>
#include <Arduino.h>
#include <MAX31855.h>
#include <Wire.h>
#include <type_traits>

namespace {

using board_check::AdcChip;

constexpr const char *TAG = "BoardCheck";

constexpr uint8_t ADC_ADDRESS = 0x48;
// Far beyond the ADS1115's 125 ms conversion at the slowest rate: if the chip is still busy, it is not one of ours.
constexpr uint32_t ADC_TIMEOUT_US = 300000;
constexpr uint32_t ADC_POLL_INTERVAL_US = 200;

constexpr size_t THERMOCOUPLE_FRAME_COUNT = 3;
// A MAX31855 converts in at most 100 ms, so frames read closer together would repeat the same data.
constexpr uint32_t THERMOCOUPLE_FRAME_GAP_MS = 120;

// The chip this build drives, taken from the type ADSAdc uses so the two cannot disagree.
constexpr AdcChip EXPECTED_ADC = std::is_same<AdsChip, ADS1015>::value ? AdcChip::Ads1015 : AdcChip::Ads1115;

const char *adcName(AdcChip chip) {
    switch (chip) {
    case AdcChip::Ads1015:
        return "ADS1015";
    case AdcChip::Ads1115:
        return "ADS1115";
    default:
        return "unknown";
    }
}

bool checkThermocoupleAmplifier(const ControllerConfig &config) {
    MAX31855 amplifier(config.maxCsPin, config.maxMisoPin, config.maxSckPin);
    amplifier.begin();

    uint32_t frames[THERMOCOUPLE_FRAME_COUNT] = {};
    for (size_t i = 0; i < THERMOCOUPLE_FRAME_COUNT; ++i) {
        if (i > 0) {
            delay(THERMOCOUPLE_FRAME_GAP_MS);
        }
        amplifier.read();
        frames[i] = amplifier.getRawData();
        ESP_LOGI(TAG, "MAX31855 frame %u: 0x%08lX", static_cast<unsigned>(i), static_cast<unsigned long>(frames[i]));
    }

    if (!board_check::max31855ReadingsPlausible(frames, THERMOCOUPLE_FRAME_COUNT)) {
        ESP_LOGE(TAG, "MAX31855: no steady, well-formed frames on CS %d / MISO %d / SCK %d", config.maxCsPin, config.maxMisoPin,
                 config.maxSckPin);
        return false;
    }
    ESP_LOGI(TAG, "MAX31855 answers, cold junction %.1f C", board_check::max31855ColdJunctionC(frames[0]));
    return true;
}

bool checkAdc(const ControllerConfig &config) {
    // Same bus settings ADSAdc::setup() uses, so a pass here means the real driver will see the chip too.
    if (!Wire1.begin(config.pressureSda, config.pressureScl, ADC_I2C_CLOCK_HZ)) {
        ESP_LOGE(TAG, "ADC: I2C bus could not start on SDA %d / SCL %d", config.pressureSda, config.pressureScl);
        return false;
    }

    bool passed = false;
    {
        // The two chip classes differ only in how they scale results, which this does not read.
        ADS1115 adc(ADC_ADDRESS, &Wire1);
        if (!adc.begin()) {
            ESP_LOGE(TAG, "ADC: nothing answers at 0x%02X on SDA %d / SCL %d", ADC_ADDRESS, config.pressureSda,
                     config.pressureScl);
        } else {
            adc.setGain(0);
            adc.setMode(1);
            adc.setDataRate(0); // slowest rate: 128 SPS on the ADS1015, 8 SPS on the ADS1115
            adc.getError();     // clear any earlier error, as ADSAdc does before a request
            adc.requestADC(0);
            const uint32_t start = micros();
            uint32_t elapsed = 0;
            bool ready = false;
            bool busError = false;
            while (true) {
                delayMicroseconds(ADC_POLL_INTERVAL_US);
                ready = adc.isReady();
                elapsed = micros() - start;
                busError = adc.getError() != ADS1X15_OK;
                if (ready || busError || elapsed > ADC_TIMEOUT_US) {
                    break;
                }
            }

            if (busError) {
                ESP_LOGE(TAG, "ADC: I2C error while waiting for a conversion");
            } else if (!ready) {
                ESP_LOGE(TAG, "ADC: no conversion finished within %lu us", static_cast<unsigned long>(ADC_TIMEOUT_US));
            } else {
                const AdcChip found = board_check::classifyAdcConversion(elapsed);
                ESP_LOGI(TAG, "ADC conversion at the slowest rate took %lu us: %s (this build drives an %s)",
                         static_cast<unsigned long>(elapsed), adcName(found), adcName(EXPECTED_ADC));
                passed = found == EXPECTED_ADC;
                if (!passed) {
                    ESP_LOGE(TAG, "ADC: this is not the %s this firmware was built for. Use the matching env.",
                             adcName(EXPECTED_ADC));
                }
            }
        }
    }

    Wire1.end(); // leave the bus as found; ADSAdc::setup() starts it again
    return passed;
}

} // namespace

bool verifyGaggiuinoV3Hardware(const ControllerConfig &config) {
    // Run every check so one pass of the log shows all that is wrong.
    const bool thermocouple = checkThermocoupleAmplifier(config);
    const bool adc = checkAdc(config);
    return thermocouple && adc;
}

#endif // GAGGIUINO_V3
