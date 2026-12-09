// STM32 port, T-72: the glue of the pressure ADC's I2C bus recovery and of the stale-pressure guard (gm_pressure_guard.h).
// The decisions, and why, are in gm_i2c_recovery_logic.h and gm_pressure_guard_logic.h. Not yet run on the machine.
#ifdef GM_PLATFORM_STM32

#include <Arduino.h>
#include <Wire.h>
#include <esp_timer.h>
#include <gm_pressure_guard.h>

namespace {

constexpr const char *LOG_TAG = "PressureGuard";

// Written by the ADC task (gm_pressure_sample), read by the pump and loop tasks: always under `freshnessMux`.
portMUX_TYPE freshnessMux = portMUX_INITIALIZER_UNLOCKED;
pressure_guard::Freshness freshness;

i2c_recovery::Monitor bus; // the ADC task only

pressure_guard::Freshness freshnessNow() {
    portENTER_CRITICAL(&freshnessMux);
    const pressure_guard::Freshness copy = freshness;
    portEXIT_CRITICAL(&freshnessMux);
    return copy;
}

// The I2C lines as open-drain GPIO outputs: HIGH lets the line go to the board's 10 k pull-ups (R23, R24, L-017), LOW pulls
// it down. In this mode the F411 still reads the level on the pin. 5 us half clocks are 100 kHz, which the TXS0102 between
// the BlackPill and the ADS1015 (L-017) passes in standard mode.
class PinLines {
  public:
    PinLines(uint8_t sdaPin, uint8_t sclPin) : _sda(sdaPin), _scl(sclPin) {}
    bool sda() const { return digitalRead(_sda) == HIGH; }
    bool scl() const { return digitalRead(_scl) == HIGH; }
    void setSda(bool high) { digitalWrite(_sda, high ? HIGH : LOW); }
    void setScl(bool high) { digitalWrite(_scl, high ? HIGH : LOW); }
    void halfClock() { delayMicroseconds(5); }

  private:
    uint8_t _sda;
    uint8_t _scl;
};

i2c_recovery::Result recoverBus(uint8_t sdaPin, uint8_t sclPin, uint32_t clockHz) {
    // end() resets the I2C controller through RCC, which clears a stuck BUSY flag, stops its clock and leaves both pins
    // analog, so the pull-ups hold the lines high. Set the output latch high before the pins become outputs: an output that
    // started low would pull SDA down while SCL is high, a START.
    Wire1.end();
    digitalWrite(sclPin, HIGH);
    digitalWrite(sdaPin, HIGH);
    pinMode(sclPin, OUTPUT_OPEN_DRAIN);
    pinMode(sdaPin, OUTPUT_OPEN_DRAIN);
    PinLines lines(sdaPin, sclPin);
    const i2c_recovery::Result result = i2c_recovery::clockFree(lines);
    // begin() hands both pins back to the I2C controller and starts it again. If SDA is still low it first clocks the bus
    // 20 times itself (TwoWire::recoverBus()), which does no harm.
    Wire1.begin(sdaPin, sclPin, clockHz);
    return result;
}

} // namespace

bool gm_adc_bus_step(bool failed, bool delivered, uint8_t sdaPin, uint8_t sclPin, uint32_t clockHz) {
    const int64_t now = esp_timer_get_time();
    const uint32_t before = bus.episodeRecoveries();
    const bool recover = bus.step(failed, delivered, now);
    if (before > 0 && bus.episodeRecoveries() == 0)
        ESP_LOGI(LOG_TAG, "ADC answers again after %lu bus recoveries", static_cast<unsigned long>(before));
    if (!recover)
        return false;
    const i2c_recovery::Result result = recoverBus(sdaPin, sclPin, clockHz);
    bus.recovered(esp_timer_get_time());
    ESP_LOGW(LOG_TAG,
             "ADC I2C: %u failed steps in a row; bus recovered with %u clocks, SDA %s, SCL %s (recovery %lu, next no sooner than "
             "%lu ms)",
             static_cast<unsigned>(i2c_recovery::FAILURES_BEFORE_RECOVERY), static_cast<unsigned>(result.clocks),
             result.sdaHigh ? "high" : "still low", result.sclHigh ? "high" : "stuck low",
             static_cast<unsigned long>(bus.episodeRecoveries()), static_cast<unsigned long>(bus.waitMs()));
    return true;
}

void gm_pressure_watch_start() {
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&freshnessMux);
    freshness.start(now);
    portEXIT_CRITICAL(&freshnessMux);
}

void gm_pressure_sample() {
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&freshnessMux);
    const int64_t gap = freshness.sample(now);
    portEXIT_CRITICAL(&freshnessMux);
    if (gap > 0)
        ESP_LOGW(LOG_TAG, "Pressure samples again after none for %lu ms", static_cast<unsigned long>(gap / 1000));
}

bool gm_pressure_stale() {
    // The time first: a sample that lands after it then counts as fresh, never as stale.
    const int64_t now = esp_timer_get_time();
    return freshnessNow().stale(now);
}

pressure_guard::Action gm_pressure_decide(bool regulating, bool raised) {
    const int64_t now = esp_timer_get_time();
    return pressure_guard::decide(now, freshnessNow(), regulating, raised);
}

uint32_t gm_pressure_age_ms() {
    const int64_t now = esp_timer_get_time();
    const int64_t age = freshnessNow().ageUs(now) / 1000;
    return age < 0 ? 0 : age > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(age);
}

#endif // GM_PLATFORM_STM32
