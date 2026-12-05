"""Source selection and shim injection for the STM32 controller spike (env:controller-stm32-blackpill).

1. Drop the ESP-only translation units. The controller env pulls in NanoPbComm as one library; its BLE transports
   (NimBLE), display-side client and UART OTA sender have no use on the STM32, and several do not compile there.
2. Force-include ports/stm32/stm32_compat/src/esp_compat.h into the project's own C++ sources only (src/controller, lib/*
   and the shim itself),
   not into the Arduino core or third-party libraries, which neither need it nor can see the headers it pulls in.
"""

Import("env")  # noqa: F821


def skip_node(node):
    return None


for pattern in (
    "*/NanoPbComm/src/ble/*",
    "*/NanoPbComm/src/GaggiMateClient.cpp",
    "*/NanoPbComm/src/uart/UartOtaSender.cpp",
):
    env.AddBuildMiddleware(skip_node, pattern)  # noqa: F821


def force_include(lib_env, node):
    # Called with the environment of whichever builder owns the node, so a library keeps its own include paths.
    return lib_env.Object(node, CXXFLAGS=lib_env["CXXFLAGS"] + ["-include", "esp_compat.h"])


# The leading * matters: the node paths are relative on one machine and absolute on another. PSM is a git dependency
# that calls attachInterrupt() with an int mode, which the ArduinoCore-API based STM32 core 3 rejects (see esp_compat.h).
for pattern in ("*lib/*", "*src/controller/*", "*ports/stm32/*", "*/PSM/src/*"):
    env.AddBuildMiddleware(force_include, pattern)  # noqa: F821
