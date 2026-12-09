#pragma once
// STM32 port, T-72: the pressure ADC's I2C bus recovery and the stale-pressure guard. The decisions are in
// gm_i2c_recovery_logic.h and gm_pressure_guard_logic.h, which say why; the functions below are the glue, defined in
// src/controller/stm32_pressure_guard.cpp.
//
// For C++ translation units of env:controller-stm32-blackpill only; callers guard it with GM_PLATFORM_STM32.
#include <stdint.h>

#include "gm_i2c_recovery_logic.h"
#include "gm_pressure_guard_logic.h"

// ADSAdc::loop() calls this once per step, on the ADC task, with the bus held. failed: the step counted an error;
// delivered: it produced a sample. After FAILURES_BEFORE_RECOVERY failed steps in a row, and no sooner than the wait
// gm_i2c_recovery_logic.h sets, it recovers the bus: TwoWire end(), the clocks and STOP on SDA and SCL as GPIO, TwoWire
// begin(sda, scl, clockHz). It logs each recovery, and the first sample after them. Returns true if it recovered the bus;
// the caller then drops the conversion it had pending.
bool gm_adc_bus_step(bool failed, bool delivered, uint8_t sdaPin, uint8_t sclPin, uint32_t clockHz);

// PressureSensor::setup() arms the stale check; PressureSensor::onReading() reports each valid sample (ADC task) and logs
// the first sample after a stale gap, with the gap's length.
void gm_pressure_watch_start();
void gm_pressure_sample();

// No pressure sample for more than pressure_guard::STALE_MS (any task).
bool gm_pressure_stale();

// GaggiMateController::checkPressureReading() asks this on every pass of the loop task: pressure_guard::decide() on the
// samples so far. regulating: the pump has a pressure or flow target; raised: the controller's error is the pressure sensor
// error. The caller acts on the answer and logs it.
pressure_guard::Action gm_pressure_decide(bool regulating, bool raised);

// Time since the last pressure sample, in ms, for the log.
uint32_t gm_pressure_age_ms();
