// Only the wide display's drinks build draws it: the flag is set by the env that compiles this directory.
#if defined(GM_DRINKS)

#include "DrinksAsk.h"

#include "DrinksAssets.h"
#include "DrinksWidgets.h"
#include <DrinksPlugin.h>
#include <cstdint>
#include <display/core/Controller.h>
#include <display/ui/default/DefaultUI.h>
#include <eez/actions.h>

using namespace drinks_ui;

namespace {
constexpr int kButtonW = 150;
constexpr int kButtonH = 48;
constexpr int kTextW = 460;
} // namespace

void DrinksAsk::init() {
    _root = plain(lv_layer_top());
    lv_obj_set_size(_root, kWidth, kHeight);
    lv_obj_set_pos(_root, 0, kTop);
    lv_obj_set_style_bg_color(_root, lv_color_hex(0x0A0E14), 0);
    lv_obj_set_style_bg_opa(_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(_root, LV_OBJ_FLAG_CLICKABLE); // nothing under it takes a press

    _title = label(_root, &drinks_font_text_24, cream());
    _text = label(_root, &drinks_font_text_16, lv_color_hex(0xB8BCC4));
    lv_obj_set_width(_text, kTextW);
    lv_obj_set_style_text_align(_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(_text, LV_LABEL_LONG_WRAP);

    auto button = [&](int x, bool filled, lv_obj_t **text) {
        lv_obj_t *b = plain(_root);
        lv_obj_set_size(b, kButtonW, kButtonH);
        lv_obj_set_pos(b, x - kButtonW / 2, 186 - kTop - kButtonH / 2);
        lv_obj_set_style_radius(b, kButtonH / 2, 0);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, cream(), 0);
        lv_obj_set_style_bg_color(b, cream(), 0);
        lv_obj_set_style_bg_opa(b, filled ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        *text = label(b, &drinks_font_text_20, filled ? lv_color_black() : cream());
        lv_obj_add_event_cb(b, onButton, LV_EVENT_CLICKED, this);
        return b;
    };
    button(kWidth / 2 - 90, true, &_noLabel); // the safe answer is the filled one
    lv_obj_set_user_data(button(kWidth / 2 + 90, false, &_yesLabel), reinterpret_cast<void *>(1));
    lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
}

void DrinksAsk::show(Question q) {
    _shown = q;
    setHidden(_root, q == Question::None);
    if (q == Question::None)
        return;
    const bool group = q == Question::Group;
    lv_label_set_text(_title, group ? "The group isn't fully warm yet" : "Brew anyway?");
    lv_label_set_text(_text, group ? "The first shot may come out cooler." : _warnings.c_str());
    lv_label_set_text(_noLabel, group ? "Wait" : "Back");
    lv_label_set_text(_yesLabel, group ? "Brew now" : "Brew");
    // Upstream's warning dialog covers the status bar too, so this one does; the group's question leaves it.
    lv_obj_set_pos(_root, 0, group ? kTop : 0);
    lv_obj_set_height(_root, group ? kHeight : kHeight + kTop);
    lv_obj_set_style_pad_top(_root, group ? 0 : kTop, 0);
    lv_obj_center(_noLabel);
    lv_obj_center(_yesLabel);
    lv_obj_update_layout(_root);
    centreAt(_title, kWidth / 2, 62 - kTop);
    centreAt(_text, kWidth / 2, 112 - kTop);
    lv_obj_move_foreground(_root); // over the screens built after it
}

void DrinksAsk::loop() {
    Question want = Question::None;
    if (_ui->isBrewConfirmVisible()) {
        want = Question::Warnings;
        const std::string warnings = _controller->getWarnings().getLabels().c_str();
        if (warnings != _warnings) {
            _warnings = warnings;
            if (_shown == want)
                show(want); // the list changed while it showed
        }
    } else if (DrinksPlugin::instance().askingAboutGroup()) {
        want = Question::Group;
    }
    if (want != _shown)
        show(want);
}

void DrinksAsk::onButton(lv_event_t *e) {
    auto *self = static_cast<DrinksAsk *>(lv_event_get_user_data(e));
    const bool yes = lv_obj_get_user_data(lv_event_get_current_target(e)) != nullptr;
    if (self->_shown == Question::Warnings) {
        // As upstream's warning dialog answers.
        if (yes)
            action_on_warning_ignore(e);
        else
            action_on_warning_back(e);
    } else if (yes) {
        DrinksPlugin::instance().brewNow();
    } else {
        DrinksPlugin::instance().dontBrew();
    }
    self->loop();
}

#endif // GM_DRINKS
