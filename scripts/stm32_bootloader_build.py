"""SQ-02 stage 1 (T-30): the settings of env:stm32-bootloader that build_flags cannot carry.

- The device and core headers come from two packages the controller env already installs (platform_packages of the env).
  Their folders are asked from the platform here: `${platformio.packages_dir}` in build_flags loses its backslashes on Windows.
- build_flags go to the C and the C++ compiler alike, so the C++-only flags are here.
- The bootloader has its own start-up code (src/stm32_bootloader/boot_start.cpp), so it links without the toolchain's
  (-nostartfiles), and it has no static constructors or thread-safe statics to set up.
"""

import sys
from os.path import isdir, join

Import("env")  # noqa: F821

platform = env.PioPlatform()  # noqa: F821
includes = []
for package, parts in (
    ("framework-cmsis", ("CMSIS", "Core", "Include")),
    ("framework-arduinoststm32", ("system", "Drivers", "CMSIS", "Device", "ST", "STM32F4xx", "Include")),
):
    folder = platform.get_package_dir(package)
    path = join(folder, *parts) if folder else None
    if not path or not isdir(path):
        sys.stderr.write("stm32_bootloader_build.py: %s is not installed (%s); build controller-stm32-blackpill once\n"
                         % (package, path))
        env.Exit(1)  # noqa: F821
    includes.append(path)

env.Append(  # noqa: F821
    CPPPATH=includes,
    CXXFLAGS=["-std=gnu++17", "-fno-threadsafe-statics", "-fno-use-cxa-atexit"],
    LINKFLAGS=["-nostartfiles", "-Wl,--print-memory-usage"],
)
