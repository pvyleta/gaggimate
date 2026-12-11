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
std::atomic<unsigned long> lastModulePingTime{0}; // written on the comms task, read on the loop task
#endif
#ifdef GM_HEATER_RISE_TRIP
heater_rise_guard::Guard heaterRiseGuard; // one controller; used on the loop task only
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
#ifdef GM_HEATER_RISE_GUARD
    // Holds the outputs off while a stop is latched, and, with GM_HEATER_RISE_TRIP (shelved, off), stops a heater that runs
    // hard while the boiler's reading does not rise (T-77, T-95).
    holdLatch(c);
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

// A boiler, pump, valve or autotune command checks errorState on the comms task, then applies itself. If a trip on another
// task (the loop's, or the thermocouple's) latches the error in between, the command lands after the stop, and
// thermalRunawayShutdown() returns at once from then on. Here, on every loop pass (about every 250 ms), whatever is found on
// while the error is latched is stopped again; no new command gets past the error check once it is set. This covers every
// caller of the shutdown.
void GmControllerHooks::holdLatch(GaggiMateController &c) {
    latch_hold::Outputs outputs{};
    outputs.heaterOn = (c.heater != nullptr && (c.heater->getSetpoint() > 0.0f || c.heater->isAutotuning())) ||
                       (c.heater2 != nullptr && (c.heater2->getSetpoint() > 0.0f || c.heater2->isAutotuning()));
    const float pumpPower = c.pump != nullptr && c.pump->getPumpPowerPtr() != nullptr ? *c.pump->getPumpPowerPtr() : 0.0f;
    outputs.waterOn = pumpPower > 0.0f || (c.valve != nullptr && c.valve->getState()) ||
                      (c.refill != nullptr && c.refill->getState()) || (c.aux != nullptr && c.aux->getState());
    // The zero-cross fault (T-71) latches the same way and is refused the same way, so it is held the same way.
    const bool latched = c.errorState == ERROR_CODE_RUNAWAY || c.errorState == ERROR_CODE_ZERO_CROSS;
    if (!latch_hold::outputsBackOnWhileLatched(latched, outputs))
        return;
    ESP_LOGE(c.LOG_TAG, "Output back on while a latched error stands: stopping heater, pump and valve again");
    c.stopOutputs();
}

// With GM_HEATER_RISE_TRIP, stops the heater, as an over-temperature does, when it runs hard and the boiler's reading does
// not rise (T-77); no build sets that flag (T-95). It watches the brew boiler only: the thresholds are worked out for a
// single small boiler. It reads what the heater, pump and valve were last told, as sendSensorData() does from the same task.
// The over-temperature and read-error cut-offs stay where they are; this adds a third way into the same shutdown. Without
// the flag the log says once that the check is off, so that nobody reads a quiet log as a boiler that was watched.
void GmControllerHooks::checkHeaterRise(GaggiMateController &c, unsigned long now) {
#ifdef GM_HEATER_RISE_TRIP
    if (c.heater == nullptr || c.brewTemperature == nullptr)
        return;
    const float pumpPower = c.pump != nullptr && c.pump->getPumpPowerPtr() != nullptr ? *c.pump->getPumpPowerPtr() : 0.0f;
    heater_rise_guard::Sample sample{};
    sample.nowMs = static_cast<uint32_t>(now);
    sample.temperatureC = c.brewTemperature->read();
    sample.outputPercent = c.heater->getDutyCycle();
    sample.heaterOn = c.heater->isAutotuning() || c.heater->getSetpoint() > 0.0f;
    sample.waterDrawn = pumpPower > 0.0f || (c.valve != nullptr && c.valve->getState());
    if (!heaterRiseGuard.update(sample))
        return;
    ESP_LOGE(c.LOG_TAG,
             "Heater runaway: output %.0f%% for %lu s, reading %.2f C, lowest %.2f C, from %.2f C, needs +%.0f C. "
             "Thermocouple off the boiler?",
             sample.outputPercent, static_cast<unsigned long>(heater_rise_guard::kWindowMs / 1000), sample.temperatureC,
             heaterRiseGuard.windowLowestC(), heaterRiseGuard.windowStartC(), heater_rise_guard::kMinRiseC);
    c.thermalRunawayShutdown();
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
// error and back, each in one critical section, so that a thermal runaway set at the same time by the thermocouple task is
// never overwritten or cleared from here.
void GmControllerHooks::checkPressureReading(GaggiMateController &c) {
    if (!c._config.capabilites.pressure || !c._config.capabilites.dimming)
        return;
    static portMUX_TYPE errorMux = portMUX_INITIALIZER_UNLOCKED;
    const bool regulating = static_cast<DimmedPump *>(c.pump.get())->regulatesOnPressure();
    const pressure_guard::Action action = gm_pressure_decide(regulating, c.errorState == ERROR_CODE_PRESSURE_SENSOR);
    if (action == pressure_guard::Action::NONE)
        return;
    const bool raise = action == pressure_guard::Action::RAISE;
    const size_t from = raise ? ERROR_CODE_NONE : ERROR_CODE_PRESSURE_SENSOR;
    const size_t to = raise ? ERROR_CODE_PRESSURE_SENSOR : ERROR_CODE_NONE;
    portENTER_CRITICAL(&errorMux);
    const bool changed = c.errorState == from;
    if (changed)
        c.errorState = to;
    portEXIT_CRITICAL(&errorMux);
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
    c._comms.sendError(static_cast<int>(to));
}

// Zero-cross watchdog trip (T-71, faults-and-watchdog.md 6): gm_zero_cross.h found the edges gone with the pump on, and
// already holds the pump's gate off. Stops every output and latches ERROR_CODE_ZERO_CROSS, reported to the module, until a
// restart. Latched like the thermal fault, and for the same reason: on this board the controller runs from the same mains as
// the zero-cross detector, so edges that stop while the controller runs mean a failed detector, or a mains break shorter than
// the power supply's hold-up; either way the pump can no longer be timed. A fault already latched stays the one reported.
void GmControllerHooks::zeroCrossShutdown(GaggiMateController &c) {
    c.stopOutputs();
    if (c.errorState == ERROR_CODE_RUNAWAY || c.errorState == ERROR_CODE_ZERO_CROSS)
        return;
    ESP_LOGE(c.LOG_TAG, "Zero-cross lost with the pump on: heater, pump and valve off until a restart");
    c.errorState = ERROR_CODE_ZERO_CROSS;
    c._comms.sendError(ERROR_CODE_ZERO_CROSS);
}

#ifdef GM_STM32_SLOTS
// True while a trial image may confirm itself (firmware-update.md 6): linked, a message from the module in the last 5 s, no
// error, pump and valve off. gm_slots_poll() and the task watchdog check the 60 s and the marks.
bool GmControllerHooks::slotConfirmReady(const GaggiMateController &c, unsigned long now) {
    constexpr unsigned long PING_FRESH_MS = 5000; // the module pings every 2 s while the protocol versions match
    const unsigned long ping = lastModulePingTime.load(std::memory_order_relaxed); // a reconnect sets lastPingTime too
    const float pumpPower = c.pump != nullptr && c.pump->getPumpPowerPtr() != nullptr ? *c.pump->getPumpPowerPtr() : 0.0f;
    return c._comms.isConnected() && c.errorState == ERROR_CODE_NONE && ping != 0 && ping <= now && now - ping <= PING_FRESH_MS &&
           pumpPower <= 0.0f && (c.valve == nullptr || !c.valve->getState());
}
#endif

// Idle is what the module's Standby sends: pump power 0, valve closed, heater setpoint 0, no autotune. Runs on the transport's
// task, not GmDispatch, which applies commands; the reset into the bootloader follows at once, so a late one cannot outlive it.
bool GmControllerHooks::enterUpdate(GaggiMateController &c) {
    const float pumpPower = c.pump != nullptr && c.pump->getPumpPowerPtr() != nullptr ? *c.pump->getPumpPowerPtr() : 0.0f;
    const bool idle = pumpPower >= 0.0f && (c.valve != nullptr || !c.valve->getState()) && c.heater != nullptr &&
                      c.heater->getSetpoint() <= 0.0f && !c.heater->isAutotuning() &&
                      (c.heater2 == nullptr || (c.heater2->getSetpoint() <= 0.0f && !c.heater2->isAutotuning()));
    if (!idle)
        return false;
    c.stopOutputs();
    return true;
}
