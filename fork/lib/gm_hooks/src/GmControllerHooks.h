// The fork's one way into GaggiMateController: upstream's class names it as a friend and calls it at a few fixed places, and
// the STM32 build's main (fork/stm32/app/main.cpp) calls it around that class. The STM32 code behind it is in
// fork/stm32/app/gm_controller_hooks.cpp. In every other build the hooks upstream's code calls are empty, so the stock
// controller does what it did.
#ifndef GM_CONTROLLER_HOOKS_H
#define GM_CONTROLLER_HOOKS_H

class GaggiMateController;
class GaggiMateServer;

class GmControllerHooks {
  public:
#ifdef GM_PLATFORM_STM32
    // ---- Called by GaggiMateController ------------------------------------------------------------------------------
    // After the display link's UART is set up.
    static void uartEnabled(GaggiMateServer &comms);
    // On every message from the module (handlePing()), with its time.
    static void modulePing(unsigned long now);
    // On the module's heater settings, with the brew boiler's step response from the last autotune (0 when unknown).
    static void boilerStepResponse(GaggiMateController &controller, float delayS, float lagS, float rate);
    // Around the `S` status dump.
    static void statusDumpBegin();
    static void statusDumpEnd();

    // ---- Called by the STM32 main, on the loop task unless said otherwise --------------------------------------------
    // Once, right after setup() and before the loop's first watchdog mark.
    static void setupDone(GaggiMateController &controller);
    // After each loop() pass.
    static void loopPass(GaggiMateController &controller);
    // Asked on the transport's task (GaggiMateServer's) before the controller resets into the bootloader for an update
    // (firmware-update.md 7.1). True if the machine is idle (pump power 0, valve closed, no heater setpoint, no autotune);
    // every output is then switched off.
    static bool enterUpdate(GaggiMateController &controller);

  private:
    static bool slotConfirmReady(const GaggiMateController &controller, unsigned long now);
    static void holdLatch(GaggiMateController &controller);
    static void checkHeaterRise(GaggiMateController &controller, unsigned long now);
    static void checkPressureReading(GaggiMateController &controller);
    static void zeroCrossShutdown(GaggiMateController &controller);
    static void heaterRiseShutdown(GaggiMateController &controller);
#else
    static void uartEnabled(GaggiMateServer &) {}
    static void modulePing(unsigned long) {}
    static void boilerStepResponse(GaggiMateController &, float, float, float) {}
    static void statusDumpBegin() {}
    static void statusDumpEnd() {}
#endif
};

#endif // GM_CONTROLLER_HOOKS_H
