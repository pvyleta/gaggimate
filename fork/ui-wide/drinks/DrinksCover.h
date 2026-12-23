#ifndef DRINKS_COVER_H
#define DRINKS_COVER_H

#include "DrinksWidgets.h"

// LVGL draws the active screen under the top layer in every frame, even where an opaque drinks screen hides it: under
// the running shot's coffee that doubled the drawing. An invisible object on top of the screen, below the status bar,
// claims to cover what it spans; LVGL then starts each frame there from it, and skips the screen's objects beneath.
namespace drinks_cover {

inline lv_obj_t *&blocker() {
    static lv_obj_t *obj = nullptr;
    return obj;
}

inline void onEvent(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_COVER_CHECK) {
        auto *info = static_cast<lv_cover_check_info_t *>(lv_event_get_param(e));
        if (info->res != LV_COVER_RES_MASKED)
            info->res = LV_COVER_RES_COVER; // it draws nothing: the drinks screen above draws every pixel
    } else if (lv_event_get_code(e) == LV_EVENT_DELETE) {
        blocker() = nullptr; // with its screen, rebuilt on a change of theme
    }
}

// Called once a pass, after the drinks screens have shown or hidden themselves.
inline void update(bool covered) {
    lv_obj_t *&obj = blocker();
    lv_obj_t *screen = lv_scr_act();
    if (!covered) {
        if (obj != nullptr && !lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN))
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (obj != nullptr && lv_obj_get_parent(obj) != screen) {
        lv_obj_del(obj); // clears blocker() through its DELETE event
    }
    if (obj == nullptr) {
        obj = lv_obj_create(screen);
        lv_obj_remove_style_all(obj);
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(obj, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_FLOATING);
        lv_obj_set_pos(obj, 0, drinks_ui::kTop);
        lv_obj_set_size(obj, drinks_ui::kWidth, drinks_ui::kHeight);
        lv_obj_add_event_cb(obj, onEvent, LV_EVENT_ALL, nullptr);
    }
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN))
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    if (lv_obj_get_index(obj) != static_cast<int32_t>(lv_obj_get_child_cnt(screen)) - 1)
        lv_obj_move_foreground(obj); // above anything the screen built since
}

} // namespace drinks_cover

#endif // DRINKS_COVER_H
