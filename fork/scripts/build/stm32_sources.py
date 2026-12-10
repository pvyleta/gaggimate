"""Source selection and shim injection for the STM32 controller port (env:controller-stm32-blackpill).

1. Drop the ESP-only translation units. The controller env pulls in NanoPbComm as one library; its BLE transports
   (NimBLE), display-side client and UART OTA sender have no use on the STM32, and several do not compile there. The
   full UART OTA receiver goes too (task, queue, buffers, 9 KB of RAM for a link that refuses every update); a small
   one that only refuses (UartOtaReceiverStm32.cpp) takes its place.
2. Force-include fork/stm32/lib/compat/src/esp_compat.h into the project's own C++ sources only (src/controller, lib/*, the
   shim itself and the runtime library), not into the Arduino core or third-party libraries, which neither need it nor can
   see the headers it pulls in. The boot library is left out: it is pure and builds the same in the bootloader, which has
   no Arduino.
3. Rename the fault handlers of the STM32duino FreeRTOS library out of the way, so fork/stm32/lib/runtime/src/gm_failsafe.cpp
   supplies them.
4. After the link, fail the build if any interrupt vector still points at the startup file's Default_Handler loop.
"""

import os
import subprocess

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
    # The library has no switch to leave them out. Compiling this one file with other names was chosen over the linker's
    # --allow-multiple-definition, which would let the first definition win for every symbol, and over weakening the symbols
    # in the object with objcopy, which needs a step between compile and link.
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
for pattern in ("*lib/*", "*src/controller/*", "*/PSM/src/*"):
    env.AddBuildMiddleware(force_include, pattern)  # noqa: F821


def check_unused_vectors(source, target, env):
    # gm_failsafe.cpp sends every vector that nothing handles into the fail-safe stop, by a list of names. This holds the list
    # to what was linked. The linker discards Default_Handler when no vector points at it, so finding it means a name is
    # missing: that vector would leave the outputs as they were until the watchdog reset the chip.
    nm = os.path.join(env.PioPlatform().get_package_dir("toolchain-gccarmnoneeabi"), "bin", "arm-none-eabi-nm")
    listing = subprocess.check_output([nm, target[0].get_abspath()], universal_newlines=True)
    symbols = [line.split() for line in listing.splitlines() if len(line.split()) == 3]
    default = [address for address, _, name in symbols if name == "Default_Handler"]
    if not default:
        return 0
    left = sorted(name for address, kind, name in symbols
                  if address in default and kind.isupper() and name != "Default_Handler")
    print("stm32_sources: vectors still point at Default_Handler: %s. Add each to the GM_UNUSED_VECTOR list in "
          "fork/stm32/lib/runtime/src/gm_failsafe.cpp." % (", ".join(left) or "(no names)"))
    # SCons would take the image for up to date if the sources went back to what last linked, and upload it.
    os.remove(target[0].get_abspath())
    return 1


env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", check_unused_vectors)  # noqa: F821

