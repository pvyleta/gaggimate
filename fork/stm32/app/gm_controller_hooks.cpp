// The STM32 side of GmControllerHooks: what the fork adds around upstream's GaggiMateController. It is a friend of that
// class, so it reads its state and stops its outputs; nothing here sets a setpoint or switches a load on.
#include <GmControllerHooks.h>

#include <GaggiMateController.h>
#include <LatchHold.h>
#include <atomic>
#include <esp_log.h>
#include <gm_task_watchdog.h>
#include <gm_zero_cross.h>
#include <peripherals/DimmedPump.h>
#ifdef GM_HEATER_RISE_TRIP
#include <HeaterRiseGuard.h>
#endif
#ifdef GM_REMOTE_LOG
#include <gm_remote_log.h>
#endif
#ifdef GM_STM32_SLOTS
#include <gm_slots.h>
#include <gm_slots_confirm_logic.h>
#endif
#ifdef GM_STM32_TEST_FAULT
#include "../test_fault/gm_test_fault.h" // the faulttest envs only
#endif

// GM_HEATER_RISE_TRIP does nothing without GM_HEATER_RISE_GUARD (loopPass() never calls checkHeaterRise()), so refuse that
// build.
#if defined(GM_HEATER_RISE_TRIP) && !defined(GM_HEATER_RISE_GUARD)
#error "GM_HEATER_RISE_TRIP needs GM_HEATER_RISE_GUARD (T-95)"
#endif

// The link-loss stop is a safety stop that must never be weakened (AGENTS.md hard rule 1). Its timeout lives in upstream's
// header, which the host tests cannot include, so this build pins it: a change has to edit this line too, on purpose, and
// update the sim's windows in boot.robot and plant.robot, which time the stop 21 s after the last ping.
static_assert(PING_TIMEOUT_SECONDS == 20.0, "the link-loss stop is 20 s (faults-and-watchdog.md); change it deliberately");

namespace {
#ifdef GM_STM32_SLOTS
// When the module last sent a message: a ping or a control message (handlePing()). Unlike lastPingTime it is not reset when
// the link comes up, so a reconnect alone never lets slotConfirmReady() confirm a trial image.
std::atomic<unsigned long> lastModulePingTime{0}; // written on GmDispatch (handlePing()), read on the loop task
#endif
#ifdef GM_HEATER_RISE_TRIP
heater_rise_guard::Guard heaterRiseGuard; // one controller; used on the loop task only
// The window for the boiler the module last described (boilerStepResponse()); written on GmDispatch, read on the loop task.
std::atomic<uint32_t> heaterRiseWindowMs{heater_rise_guard::kDefaultWindowMs};
#endif
} // namespace

void GmControllerHooks::uartEnabled(GaggiMateServer &comms) {
#ifdef GM_REMOTE_LOG
    gm_remote_log_attach(comms); // log and serial commands share the J1 wire, for the module's Wi-Fi
#else
    (void)comms;
#endif
}

void GmControllerHooks::modulePing(unsigned long now) {
#ifdef GM_STM32_SLOTS
    lastModulePingTime.store(now, std::memory_order_relaxed);
#else
    (void)now;
#endif
}

// The module sends the brew boiler's step response from its last autotune with the heater gains, on every connect and after
// each autotune; the heater-rise check's window follows from it (heater_rise_guard::windowMsFor(), 45 s without one).
void GmControllerHooks::boilerStepResponse(GaggiMateController &c, float delayS, float lagS, float rate) {
#ifdef GM_HEATER_RISE_TRIP
    const uint32_t ms = heater_rise_guard::windowMsFor(delayS, lagS, rate);
    if (heaterRiseWindowMs.exchange(ms) == ms)
        return;
    ESP_LOGI(c.LOG_TAG, "Heater rise window %.1f s (boiler delay %.2f s, lag %.2f s, rise %.3f C/s)",
             static_cast<double>(ms) / 1000.0, static_cast<double>(delayS), static_cast<double>(lagS), static_cast<double>(rate));
#else
    (void)c;
    (void)delayS;
    (void)lagS;
    (void)rate;
#endif
}

// The log never waits for the USB host, so a dump this long would mostly be dropped; it goes out over the next loop passes
// instead, as the transmit queue drains (gm_log_burst_* in esp_compat.h, sent from loopPass()).
void GmControllerHooks::statusDumpBegin() { gm_log_burst_begin(); }

void GmControllerHooks::statusDumpEnd() { gm_log_burst_end(); }

// T-83: the rockers' tasks are watched too; a dead one could no longer stop a shot or leave Steam mode.
void GmControllerHooks::setupDone(GaggiMateController &c) {
    c.brewBtn->watchAs(task_watchdog::TASK_BREW_SWITCH);
    c.steamBtn->watchAs(task_watchdog::TASK_STEAM_SWITCH);
}

// The order of the steps is part of their behaviour; keep it.
void GmControllerHooks::loopPass(GaggiMateController &c) {
#ifdef GM_REMOTE_LOG
    // Commands sent from the module's Wi-Fi console arrive over J1 and are handled as if typed on USB.
    char remote;
    while (gm_remote_console_read(remote))
        c.handleSerialCommand(remote);
#endif
    holdLatch(c); // holds the outputs off while an error that refuses commands stands; in every STM32 build
#ifdef GM_HEATER_RISE_GUARD
    // With GM_HEATER_RISE_TRIP, stops a heater that runs hard while the boiler's reading does not rise (T-77, #352); without
    // it, says once that the check is off.
    checkHeaterRise(c, millis());
#endif
    checkPressureReading(c); // pressure sensor error when the reading has been stale for 1 s (T-72)
    gm_task_alive(task_watchdog::TASK_LOOP);
    // The pump's gate is already off when the zero-cross stops; this stops the other outputs and tells the module (T-71).
    // It runs here and not in the tick interrupt because it logs and sends over J1.
    if (gm_zero_cross_take_fault())
        zeroCrossShutdown(c);
#ifdef GM_STM32_SLOTS
    gm_slots_poll(slotConfirmReady(c, millis())); // confirms a trial image 60 s after boot, module in contact
#endif
    gm_log_burst_send(); // sends the next lines of a held burst (the `S` dump), as many as the USB queue takes; never waits
#ifdef GM_STM32_TEST_FAULT
    gm_test_fault_poll(); // a fault on purpose for the bench and the sim (gm_test_fault.h); not in a daily image
#endif
}

// A boiler, pump, valve, alt relay or autotune command checks errorState on the link's dispatch task (GmDispatch), then applies
// itself. If a stop on another task (the thermocouple's, or the loop's: the zero-cross fault, the pressure sensor error) sets the
// error in between, the command lands after the stop. Here, on every loop pass (about every 250 ms), whatever is found on
// while such an error stands is stopped again; no new command gets past the error check once it is set. Which errors, and
// why not the link timeout, is in LatchHold.h. The pressure sensor error is the one that clears by itself, but only on this
// task (checkPressureReading()), so it cannot clear between the read below and the stop: a command it no longer refuses is
// never stopped here.
void GmControllerHooks::holdLatch(GaggiMateController &c) {
    latch_hold::Commanded commanded{};
    if (c.heater != nullptr) {
        commanded.heaterSetpoint = c.heater->getSetpoint();
        commanded.heaterAutotuning = c.heater->isAutotuning();
    }
    if (c.heater2 != nullptr) {
        commanded.heater2Setpoint = c.heater2->getSetpoint();
        commanded.heater2Autotuning = c.heater2->isAutotuning();
    }
    commanded.pumpPower = c.pump != nullptr && c.pump->getPumpPowerPtr() != nullptr ? *c.pump->getPumpPowerPtr() : 0.0f;
    // A pressure or flow target counts as the pump on, though its power may read 0: with the pressure reading stale, as under
    // the pressure sensor error, DimmedPump holds the power at 0 and would run on the target once samples come again.
    if (c.pump != nullptr && c._config.capabilites.pressure && c._config.capabilites.dimming)
        commanded.pumpHasTarget = static_cast<DimmedPump *>(c.pump.get())->regulatesOnPressure();
    commanded.valveOpen = c.valve != nullptr && c.valve->getState();
    commanded.refillOpen = c.refill != nullptr && c.refill->getState();
    commanded.auxOpen = c.aux != nullptr && c.aux->getState();
    commanded.altOn = c.alt != nullptr && c.alt->getState(); // none on a dual boiler
    const size_t error = c.errorState.load();
    if (!latch_hold::outputsBackOnWhileLatched(latch_hold::isHeld(error), latch_hold::outputsOf(commanded)))
        return;
    ESP_LOGE(c.LOG_TAG, "Output back on while error %u refuses commands: stopping heater, pump and valve again",
             static_cast<unsigned>(error));
    c.stopOutputs();
}

// With GM_HEATER_RISE_TRIP, stops every output and latches ERROR_CODE_HEATER_RISE when the heater runs hard and the boiler's
// reading does not rise within the window (T-77, #352). It watches the brew boiler only. It reads what the heater and pump
// were last told, as sendSensorData() does from the same task. The over-temperature and read-error cut-offs stay where they
// are; this is a third stop beside them, with its own error so that the module can name it. Without the flag the log says
// once that the check is off, so that nobody reads a quiet log as a boiler that was watched.
void GmControllerHooks::checkHeaterRise(GaggiMateController &c, unsigned long now) {
#ifdef GM_HEATER_RISE_TRIP
    if (c.heater == nullptr || c.brewTemperature == nullptr)
        return;
    const float pumpPower = c.pump != nullptr && c.pump->getPumpPowerPtr() != nullptr ? *c.pump->getPumpPowerPtr() : 0.0f;
    const bool autotuning = c.heater->isAutotuning();
    heaterRiseGuard.setWindowMs(heater_rise_guard::windowInForceMs(autotuning, heaterRiseWindowMs.load()));
    heater_rise_guard::Sample sample{};
    sample.nowMs = static_cast<uint32_t>(now);
    sample.temperatureC = c.brewTemperature->read();
    sample.outputPercent = c.heater->getDutyCycle();
    sample.heaterOn = autotuning || c.heater->getSetpoint() > 0.0f;
    sample.waterDrawn = pumpPower > 0.0f;
    if (!heaterRiseGuard.update(sample))
        return;
    ESP_LOGE(c.LOG_TAG,
             "Heater runaway: output %.0f%% for %.1f s, reading %.2f C, lowest %.2f C, from %.2f C, needs +%.0f C. "
             "Thermocouple off the boiler?",
             sample.outputPercent, static_cast<double>(heaterRiseGuard.windowMs()) / 1000.0, sample.temperatureC,
             heaterRiseGuard.windowLowestC(), heaterRiseGuard.windowStartC(), heater_rise_guard::kMinRiseC);
    heaterRiseShutdown(c);
#else
    (void)now;
    static bool noted = false; // the loop task only
    if (!noted) {
        noted = true;
        ESP_LOGW(c.LOG_TAG, "Heater rise check is off in this build (T-95): a boiler reading that does not rise stops nothing");
    }
#endif
}

// The pressure sensor error (T-72, gm_pressure_guard_logic.h): raised when the pressure reading has been stale for a second
// while the pump regulates on it, cleared once samples have come again for a second.
// The error is the controller's own errorState, as for a thermal runaway: the module ends the shot and shows it, the
// controller ignores commands while it stands and sends it again when the link comes back. Unlike a thermal runaway it clears
// by itself, since a pressure reading that is back is as good as before. errorState is changed only from NONE to the pressure
// error and back, each in one compare-and-set, so that a thermal runaway set at the same time by the thermocouple task is
// never overwritten or cleared from here.
void GmControllerHooks::checkPressureReading(GaggiMateController &c) {
    if (!c._config.capabilites.pressure || !c._config.capabilites.dimming)
        return;
    const bool regulating = static_cast<DimmedPump *>(c.pump.get())->regulatesOnPressure();
    const pressure_guard::Action action = gm_pressure_decide(regulating, c.errorState == ERROR_CODE_PRESSURE_SENSOR);
    if (action == pressure_guard::Action::NONE)
        return;
    const bool raise = action == pressure_guard::Action::RAISE;
    size_t from = raise ? ERROR_CODE_NONE : ERROR_CODE_PRESSURE_SENSOR;
    const size_t to = raise ? ERROR_CODE_PRESSURE_SENSOR : ERROR_CODE_NONE;
    const bool changed = c.errorState.compare_exchange_strong(from, to);
    if (!changed)
        return; // another fault stands, and it keeps the outputs off
    if (raise) {
        c.stopOutputs(); // after errorState, so that a command arriving from now on is ignored
        ESP_LOGE(c.LOG_TAG, "No pressure reading for %lu ms while the pump regulates on it: outputs off, error %d",
                 static_cast<unsigned long>(gm_pressure_age_ms()), ERROR_CODE_PRESSURE_SENSOR);
    } else {
        ESP_LOGI(c.LOG_TAG, "Pressure readings back for %lu ms: error %d cleared",
                 static_cast<unsigned long>(pressure_guard::CLEAR_MS), ERROR_CODE_PRESSURE_SENSOR);
    }
    latch_hold::reportChange(c.errorState, to, [&c](size_t error) { c._comms.sendError(static_cast<int>(error)); });
}

// Zero-cross watchdog trip (T-71, faults-and-watchdog.md 6): gm_zero_cross.h found the edges gone with the pump on, and
// already holds the pump's gate off. Stops every output and latches ERROR_CODE_ZERO_CROSS, reported to the module, until a
// restart. Latched like the thermal fault, and for the same reason: on this board the controller runs from the same mains as
// the zero-cross detector, so edges that stop while the controller runs mean a failed detector, or a mains break shorter than
// the power supply's hold-up; either way the pump can no longer be timed. A fault already latched stays the one reported: the
// error is set in one compare-and-set (latch_hold::latchUnlessLatched()), so a thermal runaway that the thermocouple task
// latches at the same moment is never overwritten. The outputs go off first, whatever the error.
void GmControllerHooks::zeroCrossShutdown(GaggiMateController &c) {
    c.stopOutputs();
    if (!latch_hold::latchUnlessLatched(c.errorState, ERROR_CODE_ZERO_CROSS))
        return;
    ESP_LOGE(c.LOG_TAG, "Zero-cross lost with the pump on: heater, pump and valve off until a restart");
    c._comms.sendError(ERROR_CODE_ZERO_CROSS);
}

// The heater-rise trip: every output off, and ERROR_CODE_HEATER_RISE latched until a restart. It uses latchUnlessLatched(),
// as the zero-cross fault does, so that an over-temperature or zero-cross fault latched at the same moment stays the one
// reported. The outputs go off first, whatever the error.
void GmControllerHooks::heaterRiseShutdown(GaggiMateController &c) {
    c.stopOutputs();
    if (!latch_hold::latchUnlessLatched(c.errorState, ERROR_CODE_HEATER_RISE))
        return;
    ESP_LOGE(c.LOG_TAG, "Boiler not heating: heater, pump and valve off until a restart");
    c._comms.sendError(ERROR_CODE_HEATER_RISE);
}

#ifdef GM_STM32_SLOTS
// True while a trial image may confirm itself (firmware-update.md 6): linked, a message from the module in the last 5 s, no
// error, pump and valve off (gm_slots::confirmReady()). gm_slots_poll() and the task watchdog check the 60 s and the marks.
bool GmControllerHooks::slotConfirmReady(const GaggiMateController &c, unsigned long now) {
    const unsigned long ping = lastModulePingTime.load(std::memory_order_relaxed); // a reconnect sets lastPingTime too
    const float pumpPower = c.pump != nullptr && c.pump->getPumpPowerPtr() != nullptr ? *c.pump->getPumpPowerPtr() : 0.0f;
    return gm_slots::confirmReady(c._comms.isConnected(), c.errorState.load(), ping, now, pumpPower,
                                  c.valve != nullptr && c.valve->getState());
}
#endif

// Idle is what the module's Standby sends: pump power 0, valve closed, heater setpoint 0, no autotune. Runs on the transport's
// task, not GmDispatch, which applies commands; the reset into the bootloader follows at once, so a late one cannot outlive it.
bool GmControllerHooks::enterUpdate(GaggiMateController &c) {
    const float pumpPower = c.pump != nullptr && c.pump->getPumpPowerPtr() != nullptr ? *c.pump->getPumpPowerPtr() : 0.0f;
    const bool idle = pumpPower <= 0.0f && (c.valve == nullptr || !c.valve->getState()) && c.heater != nullptr &&
                      c.heater->getSetpoint() <= 0.0f && !c.heater->isAutotuning() &&
                      (c.heater2 == nullptr || (c.heater2->getSetpoint() <= 0.0f && !c.heater2->isAutotuning()));
    if (!idle)
        return false;
    c.stopOutputs();
    return true;
}
