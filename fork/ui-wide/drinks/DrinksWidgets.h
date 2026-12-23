#ifndef DRINKS_WIDGETS_H
#define DRINKS_WIDGETS_H

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <lvgl.h>
#include <vector>

// What the drinks screens share: their place on the screen, the cream, and small LVGL helpers.
namespace drinks_ui {

// Below upstream's status bar, which stays visible: its temperature, warnings, Wi-Fi and clock.
constexpr int kTop = 26;
constexpr int kWidth = 536;
constexpr int kHeight = 240 - kTop;
constexpr int kButtonD = 84;
// The four columns every drinks screen lines up on, and the buttons' centre line, in the screens' own coordinates.
constexpr int kColumnX[4] = {67, 201, 335, 469};
constexpr int kButtonY = 104 - kTop;

inline lv_color_t cream() { return lv_color_hex(0xFFF4E6); }

// Text too long for its place rolls through it, slowly enough to read. LVGL's own roll redraws its label on every
// frame, each label at its own moment; here one timer moves them all together, ten times a second.
namespace rolling_detail {
constexpr uint32_t kStepMs = 100; // two pixels a step: 20 px a second, at half the redraws

inline std::vector<lv_obj_t *> &labels() {
    static std::vector<lv_obj_t *> all;
    return all;
}

inline void step(lv_timer_t *) {
    const uint32_t px = lv_tick_get() / kStepMs * 2;
    for (lv_obj_t *l : labels()) {
        lv_anim_del(l, nullptr); // LVGL restarts its own whenever the text or size changes
        auto *label = reinterpret_cast<lv_label_t *>(l);
        lv_coord_t offset = 0;
        if (lv_obj_is_visible(l)) {
            const lv_font_t *font = lv_obj_get_style_text_font(l, LV_PART_MAIN);
            lv_point_t size;
            lv_txt_get_size(&size, lv_label_get_text(l), font, lv_obj_get_style_text_letter_space(l, LV_PART_MAIN), 0,
                            LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            if (size.x > lv_obj_get_content_width(l)) {
                const uint32_t period = size.x + lv_font_get_glyph_width(font, ' ', ' ') * LV_LABEL_WAIT_CHAR_COUNT;
                offset = -static_cast<lv_coord_t>(px % period);
            }
        }
        if (label->offset.x != offset) {
            label->offset.x = offset;
            lv_obj_invalidate(l);
        }
    }
}

inline void forget(lv_event_t *e) {
    auto &all = labels();
    all.erase(std::remove(all.begin(), all.end(), lv_event_get_target(e)), all.end());
}
} // namespace rolling_detail

inline void rolling(lv_obj_t *l) {
    lv_label_set_long_mode(l, LV_LABEL_LONG_SCROLL_CIRCULAR); // draws the text a second time behind itself
    static lv_timer_t *timer = lv_timer_create(rolling_detail::step, rolling_detail::kStepMs, nullptr);
    (void)timer;
    rolling_detail::labels().push_back(l);
    lv_obj_add_event_cb(l, rolling_detail::forget, LV_EVENT_DELETE, nullptr);
}

inline lv_color_t mix(lv_color_t a, lv_color_t b, float f) {
    const uint8_t mixB = static_cast<uint8_t>(f * 255.0f + 0.5f);
    return lv_color_mix(b, a, mixB);
}

inline lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    return obj;
}

inline lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    return l;
}

inline void centreAt(lv_obj_t *obj, int x, int y) {
    lv_obj_align(obj, LV_ALIGN_TOP_LEFT, x - lv_obj_get_width(obj) / 2, y - lv_obj_get_height(obj) / 2);
}

inline lv_obj_t *circle(lv_obj_t *parent, int d, int x, int y) {
    lv_obj_t *c = plain(parent);
    lv_obj_set_size(c, d, d);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(c, x - d / 2, y - d / 2);
    return c;
}

// Every LVGL setter redraws its object, even to the value it already has, and the screens update several times a second.
inline void setHidden(lv_obj_t *obj, bool hidden) {
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden)
        return;
    if (hidden)
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

inline bool setText(lv_obj_t *l, const char *text) {
    if (std::strcmp(lv_label_get_text(l), text) == 0)
        return false;
    lv_label_set_text(l, text);
    return true;
}

inline void setY(lv_obj_t *obj, lv_coord_t y) {
    if (lv_obj_get_y(obj) != y)
        lv_obj_set_y(obj, y);
}

} // namespace drinks_ui

#endif // DRINKS_WIDGETS_H
