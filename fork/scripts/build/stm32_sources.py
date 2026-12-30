"""Source selection and shim injection for the STM32 controller port (env:controller-stm32-blackpill and its slot builds).

The rules for one library name it (library.json's "name"), so that they hold wherever PlatformIO puts its files. The
repository's own sources are picked by place: inside the project, outside .pio (a library that PlatformIO copies into
.pio/libdeps, such as NayrodPID through a file:// dependency, is not prepared).

1. Drop the ESP-only translation units of NanoPbComm. The env pulls the library in whole; its BLE transports (NimBLE),
   display-side client and UART OTA sender have no use on the STM32, and several do not compile there. The full UART OTA
   receiver goes too (task, queue and buffers, 9 KB of RAM); gm_j1's UartOtaReceiverStm32.cpp takes its place. It refuses
   every update in env:controller-stm32-blackpill and hands BEGIN and ACTIVATE to the bootloader in the slot builds.
2. Force-include fork/stm32/lib/compat/src/esp_compat.h into the C++ sources of this repository (fork/stm32/app, lib/*,
   fork/lib/*, the port's libraries) and of PSM, and give those sources the FreeRTOS headers it pulls in. The Arduino core
   and the other third-party libraries neither need it nor can see those headers. stm32_boot is left out: it is pure and
   builds the same in the bootloader, which has no Arduino.
3. Rename the fault handlers of the STM32duino FreeRTOS library out of the way, so fork/stm32/lib/runtime/src/gm_failsafe.cpp
   supplies them.
4. After the link, fail the build if any interrupt vector still points at the startup file's Default_Handler loop.
5. After the link, fail the build unless Reset_Handler's first call is __wrap_SystemInit(), which drives the outputs off.
"""

import fnmatch
import os
import subprocess

Import("env")  # noqa: F821

# Library names as PlatformIO knows them (library.json's "name", else the folder's name).
DROPPED = {
    "NanoPbComm": (
        "ble/*",
        "GaggiMateClient.cpp",
        "uart/UartOtaSender.cpp",
        "uart/UartOtaReceiver.cpp",  # replaced by UartOtaReceiverStm32.cpp: it refuses, or hands BEGIN to the bootloader (T-07)
    ),
}
NOT_PREPARED = {"stm32_boot"}
# PSM is a git dependency that calls attachInterrupt() with an int mode, which the ArduinoCore-API based STM32 core 3
# rejects (see esp_compat.h).
PREPARED_THIRD_PARTY = {"PSM"}
FREERTOS = "STM32duino FreeRTOS"
FREERTOS_RENAMED_SOURCE = "STM32FreeRTOS.c"


def _inside(path, folder):
    folder = os.path.normcase(os.path.abspath(folder))
    return os.path.normcase(path).startswith(folder + os.sep)


def _library(build_env):
    """The library builder that compiles with build_env, or None for the project's own sources and the framework."""
    # The framework's sources are compiled before the library builders exist. Asking for them then would create them
    # early, as copies of an environment that lacks the framework's include paths, so wait until PlatformIO has.
    if DefaultEnvironment().get("__PIO_LIB_BUILDERS") is None:  # noqa: F821
        return None
    return next((lb for lb in env.GetLibBuilders() if lb.env is build_env), None)  # noqa: F821


def _freertos_include_dirs():
    for lb in env.GetLibBuilders():  # noqa: F821
        if lb.name == FREERTOS:
            return lb.get_include_dirs()
    raise RuntimeError("stm32_sources: the %s library is not in the build" % FREERTOS)


PROJECT_DIR = env.subst("$PROJECT_DIR")  # noqa: F821
OUTSIDE = [env.subst("$PROJECT_WORKSPACE_DIR"), env.subst("$PROJECT_LIBDEPS_DIR")]  # noqa: F821


def _in_repository(path):
    return _inside(path, PROJECT_DIR) and not any(_inside(path, folder) for folder in OUTSIDE)


def _rename_freertos_fault_handlers(build_env, node):
    # STM32FreeRTOS.c defines these three as strong symbols that blink LED_BUILTIN with the outputs left as they were.
    # The library is linked as objects, not an archive, so a second definition would not link. Renamed, its copies are
    # unreferenced and dropped by --gc-sections; the file's other functions (idle and tick hooks) are kept.
    # The library has no switch to leave them out. Compiling this one file with other names was chosen over the linker's
    # --allow-multiple-definition, which would let the first definition win for every symbol, and over weakening the symbols
    # in the object with objcopy, which needs a step between compile and link.
    renames = ["-D%s=stm32freertos_unused_%s" % (name, name)
               for name in ("HardFault_Handler", "BusFault_Handler", "UsageFault_Handler")]
    return build_env.Object(node, CCFLAGS=build_env["CCFLAGS"] + renames)


def _prepare(build_env, node):
    # Called with the environment of whichever builder owns the node, so a library keeps its own include paths. esp_compat.h
    # includes the FreeRTOS headers, which the library dependency finder cannot see behind a forced include.
    return build_env.Object(node, CXXFLAGS=build_env["CXXFLAGS"] + ["-include", "esp_compat.h"],
                            CPPPATH=build_env["CPPPATH"] + _freertos_include_dirs())


def select_sources(build_env, node):
    path = node.srcnode().get_abspath()
    lb = _library(build_env)
    name = lb.name if lb else None
    if lb is not None and name in DROPPED:
        relative = os.path.relpath(path, lb.src_dir).replace("\\", "/")
        if any(fnmatch.fnmatch(relative, pattern) for pattern in DROPPED[name]):
            return None
    if name == FREERTOS and os.path.basename(path) == FREERTOS_RENAMED_SOURCE:
        return _rename_freertos_fault_handlers(build_env, node)
    if name in NOT_PREPARED:
        return node
    if name in PREPARED_THIRD_PARTY or _in_repository(path):
        return _prepare(build_env, node)
    return node


env.AddBuildMiddleware(select_sources)  # noqa: F821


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


def check_outputs_off_at_reset(source, target, env):
    # -Wl,--wrap=SystemInit (fork/platformio.ini) sends Reset_Handler's first call to __wrap_SystemInit() in gm_failsafe.cpp,
    # which drives the outputs off before .data, .bss and the constructors (hazard log H-04). If the flag went missing, or a
    # new startup file called something else first, the link would still succeed, the linker would drop the unused wrapper,
    # and the pins would float until setup() again. So read the first call in the linked image.
    objdump = os.path.join(env.PioPlatform().get_package_dir("toolchain-gccarmnoneeabi"), "bin", "arm-none-eabi-objdump")
    listing = subprocess.check_output([objdump, "-d", "--disassemble=Reset_Handler", target[0].get_abspath()],
                                      universal_newlines=True)
    calls = [line for line in listing.splitlines() if "\tbl\t" in line]
    if calls and calls[0].rstrip().endswith("<__wrap_SystemInit>"):
        return 0
    print("stm32_sources: Reset_Handler's first call is not __wrap_SystemInit (%s). Keep -Wl,--wrap=SystemInit in "
          "fork/platformio.ini: it drives the outputs off at reset." % (calls[0].strip() if calls else "no call found"))
    os.remove(target[0].get_abspath())
    return 1


env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", check_outputs_off_at_reset)  # noqa: F821

