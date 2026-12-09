// STM32 port: the image info block of a slot build (fork/docs/STM32-PORT.md 13.3), which tells the bootloader and
// fork/scripts/build/gm_slot_header.py what the image is. It is defined here, with the application, and not in the runtime library
// (fork/stm32/lib/runtime/src/gm_slots.cpp), because it carries the version stamp of src/version.h, which a library cannot see.
#if defined(GM_PLATFORM_STM32) && defined(GM_STM32_SLOTS)

#include <gm_slots.h>
#include <gm_slots_logic.h>
#include <stdint.h>
#include <version.h>

namespace gs = gm_slots;

static_assert(sizeof(BUILD_GIT_VERSION) <= gs::VERSION_BYTES, "the version stamp does not fit the image info block");

// Found by scanning the image for its magic, so it can sit anywhere 16 B aligned. gm_slots_poll() refers to it, which keeps
// --gc-sections from dropping it; fork/scripts/build/stm32_slot_image.py fails the build if it is missing.
extern "C" __attribute__((used, aligned(16))) const gs::ImageInfo gm_image_info = {
    gs::IMAGE_INFO_MAGIC, ~gs::IMAGE_INFO_MAGIC, gs::IMAGE_INFO_VERSION, GM_STM32_SLOT, static_cast<uint8_t>(gs::LAYOUT), 0, 0,
    BUILD_GIT_VERSION};

#endif // GM_PLATFORM_STM32 && GM_STM32_SLOTS
