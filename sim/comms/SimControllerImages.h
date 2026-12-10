// The controller builds the simulator "carries" (fork/display/ControllerSlots.cpp): the shape of the generated
// controller_images.h with made-up contents. SimJ1's controller takes them without looking inside.
#pragma once

#include <stdint.h>

#define GM_CONTROLLER_IMAGE_COUNT 2

struct ControllerImage {
    const uint8_t *data;
    uint32_t size;
    uint8_t md5[16];
};

static const uint8_t gSimControllerImage[16 * 1024] = {};
static const ControllerImage CONTROLLER_IMAGES[2] = {{gSimControllerImage, sizeof(gSimControllerImage), {0xA1}},
                                                     {gSimControllerImage, sizeof(gSimControllerImage), {0xB1}}};
static const char *const CONTROLLER_IMAGES_VERSION = "sim-new";
