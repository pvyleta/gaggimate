#ifndef DRINKS_WIDGETS_H
#define DRINKS_WIDGETS_H

#include <cstdint>
#include <cstring>
#include <lvgl.h>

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

// Text too long for its place rolls through it, slowly enough to read.
inline void rolling(lv_obj_t *l) {
    lv_label_set_long_mode(l, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_anim_speed(l, 22, 0); // px per second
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
