// STM32 port: the zero-cross watchdog of the pump's gate (T-71). What it does and why: gm_zero_cross.h and
// gm_zero_cross_logic.h; the design and its alternatives: fork/docs/STM32-PORT.md section 16.
//
// Three contexts share the watchdog. The edge hook runs in the zero-cross interrupt (EXTI0, priority 6). The tick hook runs in
// the SysTick interrupt, which FreeRTOS's port enters with interrupts up to its syscall ceiling (5) masked, so no edge can
// interleave with it; it masks them itself too, in case that changes. Tasks touch the state only inside a critical section,
// or with a single store (the demand flag).
#ifdef GM_PLATFORM_STM32

#include <Arduino.h>
#include <GaggiuinoV3Outputs.h>
#include <STM32FreeRTOS.h>
#include <gm_zero_cross.h>

namespace {

zero_cross::Watchdog watchdog;
volatile bool pumpDemand = false;
volatile bool faultPending = false;

// PA1, from the same table the fail-safe uses. PSM writes it with digitalWrite() on the same pin (ControllerConfig.h).
GPIO_TypeDef *gatePort() { return get_GPIO_Port(STM_PORT(digitalPinToPinName(GAGGIUINO_V3_PUMP.pin))); }
uint32_t gateMask() { return STM_LL_GPIO_PIN(digitalPinToPinName(GAGGIUINO_V3_PUMP.pin)); }

// The output data register: the level the controller drives, which is what PSM set.
bool gateHigh() { return LL_GPIO_IsOutputPinSet(gatePort(), gateMask()) != 0; }

// One write to the port's reset register: atomic, so it cannot undo another bit of the port.
void gateLow() { LL_GPIO_ResetOutputPin(gatePort(), gateMask()); }

} // namespace

// PSM declares this hook weak and calls it at every edge it accepts (after its 4 ms debounce), before it decides the gate.
void onPSMInterrupt() {
    if (watchdog.edge(millis()) && _thePSM != nullptr)
        _thePSM->set(0); // latched: the decision that follows keeps the gate off
}

// FreeRTOS calls this from the SysTick interrupt every tick (1 ms), also while the scheduler is suspended.
extern "C" void vApplicationTickHook(void) {
    const UBaseType_t mask = taskENTER_CRITICAL_FROM_ISR();
    const zero_cross::TickResult result = watchdog.tick(millis(), gateHigh(), pumpDemand);
    if (result.cutGate)
        gateLow();
    if (result.fault)
        faultPending = true;
    taskEXIT_CRITICAL_FROM_ISR(mask);
}

void gm_zero_cross_demand(bool on) { pumpDemand = on; }

// Called after PSM's level was set to 0, so an edge that comes in between also leaves the gate low.
void gm_pump_gate_off() { gateLow(); }

bool gm_zero_cross_take_fault() {
    taskENTER_CRITICAL();
    const bool pending = faultPending;
    faultPending = false;
    const zero_cross::Trip trip = watchdog.trip();
    taskEXIT_CRITICAL();
    if (pending) {
        if (trip.edgeSeen)
            ESP_LOGE("ZeroCross", "No zero-cross edge for %lu ms with the gate %s and the pump %s: gate held off until restart",
                     static_cast<unsigned long>(trip.sinceEdgeMs), trip.gateHigh ? "high" : "low", trip.demand ? "on" : "off");
        else
            ESP_LOGE("ZeroCross", "Gate high before any zero-cross edge: gate held off until restart");
    }
    return pending;
}

#endif // GM_PLATFORM_STM32
