"""Source selection and shim injection for the STM32 controller port (env:controller-stm32-blackpill).

1. Drop the ESP-only translation units. The controller env pulls in NanoPbComm as one library; its BLE transports
   (NimBLE), display-side client and UART OTA sender have no use on the STM32, and several do not compile there. The
   full UART OTA receiver goes too (task, queue, buffers, 9 KB of RAM for a link that refuses every update); a small
   one that only refuses (UartOtaReceiverStm32.cpp) takes its place.
2. Force-include fork/stm32/lib/compat/src/esp_compat.h into the project's own C++ sources only (src/controller,
   fork/stm32/src, lib/*, the shim itself and the runtime library), not into the Arduino core or third-party libraries, which neither need it nor can
   see the headers it pulls in. The boot library is left out: it is pure and builds the same in the bootloader, which has
   no Arduino.
3. Rename the fault handlers of the STM32duino FreeRTOS library out of the way, so fork/stm32/lib/runtime/src/gm_failsafe.cpp
   supplies them.
"""

Import("env")  # noqa: F821


def skip_node(node):
    return None


for pattern in (
    "*/NanoPbComm/src/ble/*",
    "*/NanoPbComm/src/GaggiMateClient.cpp",
    "*/NanoPbComm/src/uart/UartOtaSender.cpp",
    "*/NanoPbComm/src/uart/UartOtaReceiver.cpp",  # replaced by UartOtaReceiverStm32.cpp, which only refuses (T-07)
):
    env.AddBuildMiddleware(skip_node, pattern)  # noqa: F821


def rename_freertos_fault_handlers(lib_env, node):
    # STM32FreeRTOS.c defines these three as strong symbols that blink LED_BUILTIN with the outputs left as they were.
    # The library is linked as objects, not an archive, so a second definition would not link. Renamed, its copies are
    # unreferenced and dropped by --gc-sections; the file's other functions (idle and tick hooks) are kept.
    renames = ["-D%s=stm32freertos_unused_%s" % (name, name)
               for name in ("HardFault_Handler", "BusFault_Handler", "UsageFault_Handler")]
    return lib_env.Object(node, CCFLAGS=lib_env["CCFLAGS"] + renames)


env.AddBuildMiddleware(rename_freertos_fault_handlers, "*/STM32duino FreeRTOS/src/STM32FreeRTOS.c")  # noqa: F821


def force_include(lib_env, node):
    # The boot library sits under a lib/ folder too, which the first pattern below matches; it stays as it is.
    if "fork/stm32/lib/boot/" in node.srcnode().get_abspath().replace("\\", "/"):
        return node
    # Called with the environment of whichever builder owns the node, so a library keeps its own include paths.
    return lib_env.Object(node, CXXFLAGS=lib_env["CXXFLAGS"] + ["-include", "esp_compat.h"])


# The leading * matters: the node paths are relative on one machine and absolute on another. "*lib/*" takes upstream's
# libraries in lib/ and the port's in fork/stm32/lib/; the patterns must not overlap, or a source is wrapped twice. PSM is a
# git dependency that calls attachInterrupt() with an int mode, which the ArduinoCore-API based STM32 core 3 rejects (see
# esp_compat.h).
for pattern in ("*lib/*", "*src/controller/*", "*fork/stm32/src/*", "*/PSM/src/*"):
    env.AddBuildMiddleware(force_include, pattern)  # noqa: F821
