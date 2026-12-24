// Only the wide display's drinks build draws it: the flag is set by the env that compiles this directory.
#if defined(GM_DRINKS)

#include "DrinksAsk.h"

#include "DrinksAssets.h"
#include "DrinksWidgets.h"
#include <DrinksPlugin.h>
#include <cstdint>

using namespace drinks_ui;

namespace {
constexpr int kButtonW = 150;
constexpr int kButtonH = 48;
} // namespace

void DrinksAsk::init() {
    _root = plain(lv_layer_top());
    lv_obj_set_size(_root, kWidth, kHeight);
    lv_obj_set_pos(_root, 0, kTop);
    lv_obj_set_style_bg_color(_root, lv_color_hex(0x0A0E14), 0);
    lv_obj_set_style_bg_opa(_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(_root, LV_OBJ_FLAG_CLICKABLE); // nothing under it takes a press

    lv_obj_t *title = label(_root, &drinks_font_text_24, cream());
    lv_label_set_text(title, "The group isn't fully warm yet");
    lv_obj_update_layout(title);
    centreAt(title, kWidth / 2, 70 - kTop);
    lv_obj_t *text = label(_root, &drinks_font_text_16, lv_color_hex(0xB8BCC4));
    lv_label_set_text(text, "The first shot may come out cooler.");
    lv_obj_update_layout(text);
    centreAt(text, kWidth / 2, 110 - kTop);

    auto button = [&](const char *name, int x, bool filled) {
        lv_obj_t *b = plain(_root);
        lv_obj_set_size(b, kButtonW, kButtonH);
        lv_obj_set_pos(b, x - kButtonW / 2, 176 - kTop - kButtonH / 2);
        lv_obj_set_style_radius(b, kButtonH / 2, 0);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, cream(), 0);
        lv_obj_set_style_bg_color(b, cream(), 0);
        lv_obj_set_style_bg_opa(b, filled ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *l = label(b, &drinks_font_text_20, filled ? lv_color_black() : cream());
        lv_label_set_text(l, name);
        lv_obj_center(l);
        lv_obj_add_event_cb(b, onButton, LV_EVENT_CLICKED, this);
        return b;
    };
    button("Wait", kWidth / 2 - 90, true); // the safe answer is the filled one
    lv_obj_set_user_data(button("Brew now", kWidth / 2 + 90, false), reinterpret_cast<void *>(1));
    lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
}

void DrinksAsk::loop() {
    const bool ask = DrinksPlugin::instance().askingAboutGroup();
    if (ask == _shown)
        return;
    _shown = ask;
    setHidden(_root, !ask);
    if (ask)
        lv_obj_move_foreground(_root); // over the screens built after it
}

void DrinksAsk::onButton(lv_event_t *e) {
    auto *self = static_cast<DrinksAsk *>(lv_event_get_user_data(e));
    const bool brew = lv_obj_get_user_data(lv_event_get_current_target(e)) != nullptr;
    if (brew)
        DrinksPlugin::instance().brewNow();
    else
        DrinksPlugin::instance().dontBrew();
    self->loop();
}

#endif // GM_DRINKS
