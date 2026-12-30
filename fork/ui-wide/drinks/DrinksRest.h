#ifndef DRINKS_REST_H
#define DRINKS_REST_H

#include <cstdint>
#include <lvgl.h>

namespace drinks_ui {

// A touch longer than this is no tap on a button that starts the pump or the heater: water or a cloth that lay on it goes
// away (H-08 in the hazard log, #519).
constexpr uint32_t kTapMaxMs = 1000;

// In a CLICKED handler: whether the touch that ends lay on the glass for too long to be a tap.
inline bool restedTouch() {
    const lv_indev_t *indev = lv_indev_get_act();
    return indev != nullptr && lv_tick_elaps(indev->proc.pr_timestamp) > kTapMaxMs;
}

} // namespace drinks_ui

#endif // DRINKS_REST_H
