// Only the wide display's drinks build draws it: the flag is set by the env that compiles this directory.
#if defined(GM_DRINKS)

#include "DrinksAsk.h"

#include "DrinksAssets.h"
#include "DrinksRest.h"
#include "DrinksWidgets.h"
#include <DrinksPlugin.h>
#include <GroupView.h>
#include <GuardView.h>
#include <cstdint>
#include <cstdio>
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
    _text = label(_root, &drinks_font_text_20, creamMuted());
    lv_obj_set_width(_text, kTextW);
    lv_obj_set_style_text_align(_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(_text, LV_LABEL_LONG_WRAP);

    auto button = [&](int x, lv_obj_t **text) {
        lv_obj_t *b = plain(_root);
        lv_obj_set_size(b, kButtonW, kButtonH);
        lv_obj_set_pos(b, x - kButtonW / 2, 186 - kTop - kButtonH / 2);
        lv_obj_set_style_radius(b, kButtonH / 2, 0);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, cream(), 0);
        lv_obj_set_style_bg_color(b, cream(), 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        *text = label(b, &drinks_font_text_20, cream());
        lv_obj_add_event_cb(b, onButton, LV_EVENT_CLICKED, this);
        return b;
    };
    button(kWidth / 2 - 90, &_noLabel);
    _yes = button(kWidth / 2 + 90, &_yesLabel);
    lv_obj_set_user_data(_yes, reinterpret_cast<void *>(1));
    lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
}

namespace {
struct Wording {
    const char *title, *text, *no, *yes; // yes nullptr: one button
};

const char *groupText(const group_view::GroupView &g, int target, char *buf, unsigned n) {
    const uint32_t minutes = group_view::readyMinutes(g);
    int used = 0;
    if (g.groupTempC >= 0.0f)
        used = std::snprintf(buf, n, "Group ~%d\xC2\xB0, target %d\xC2\xB0", wholeDegrees(g.groupTempC), target);
    if (minutes > 0 && used >= 0 && static_cast<unsigned>(used) < n)
        std::snprintf(buf + used, n - used, used > 0 ? ", warm in %u min" : "Warm in %u min", static_cast<unsigned>(minutes));
    else if (used <= 0)
        buf[0] = '\0';
    return buf;
}

Wording resultWording(uint8_t result) {
    using R = guard_view::GuardView::Result;
    switch (static_cast<R>(result)) {
    case R::Cooled:
        return {"Cooled", "Close the steam valve.", "OK", nullptr};
    case R::Stalled:
        return {"Not cooling", "Check the steam valve and the tank.", "OK", nullptr};
    case R::TimedOut:
        return {"Not cool yet", "Close the steam valve.\nCheck the tank and start again.", "OK", nullptr};
    case R::TankLow:
        return {"Tank low", "Fill the tank, and close the steam valve.", "OK", nullptr};
    default:
        return {"Cooling stopped", "Close the steam valve.", "OK", nullptr};
    }
}
} // namespace

void DrinksAsk::fill(lv_obj_t *text, bool filled) {
    lv_obj_set_style_bg_opa(lv_obj_get_parent(text), filled ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(text, filled ? lv_color_black() : cream(), 0);
}

void DrinksAsk::show(Question q) {
    _shown = q;
    setHidden(_root, q == Question::None);
    if (q == Question::None)
        return;
    Wording w{};
    switch (q) {
    case Question::Group:
        // The facts only (Petr, 2026-12-24): the group's estimated temperature, marked as one, its target and the countdown.
        w = {"The group isn't fully warm yet", _groupText.c_str(), "Wait", "Brew now"};
        break;
    case Question::Warnings:
        w = {_warningsTitle.c_str(), _warnings.c_str(), _offTarget ? "Wait" : "Back", _offTarget ? "Brew now" : "Brew"};
        break;
    case Question::Cool:
        w = {"Cool the boiler?", _coolText.c_str(), "Back", "Cool"};
        break;
    default:
        w = resultWording(_result);
        break;
    }
    lv_label_set_text(_title, w.title);
    lv_label_set_text(_text, w.text);
    lv_label_set_text(_noLabel, w.no);
    // The filled answer is the advised one: Wait before a shot, but Cool for who has just tapped Cool.
    const bool advisesYes = q == Question::Cool;
    fill(_noLabel, !advisesYes);
    fill(_yesLabel, advisesYes);
    setHidden(_yes, w.yes == nullptr);
    if (w.yes != nullptr)
        lv_label_set_text(_yesLabel, w.yes);
    // One answer sits in the middle.
    lv_obj_t *no = lv_obj_get_parent(_noLabel);
    lv_obj_set_x(no, (w.yes == nullptr ? kWidth / 2 : kWidth / 2 - 90) - kButtonW / 2);
    // Upstream's warning dialog covers the status bar too, so the brew confirm does; the others leave it.
    const bool full = q == Question::Warnings;
    lv_obj_set_pos(_root, 0, full ? 0 : kTop);
    lv_obj_set_height(_root, full ? kHeight + kTop : kHeight);
    lv_obj_set_style_pad_top(_root, full ? kTop : 0, 0);
    lv_obj_center(_noLabel);
    lv_obj_center(_yesLabel);
    lv_obj_update_layout(_root);
    centreAt(_title, kWidth / 2, 62 - kTop);
    centreAt(_text, kWidth / 2, 114 - kTop);
    lv_obj_move_foreground(_root); // over the screens built after it
}

// The brew confirm's wording: a boiler off the shot's temperature names both; the warnings set to Error follow.
void DrinksAsk::wordWarnings() {
    const guard_view::GuardView boiler = guard_view::guardView(_controller);
    std::string title = "Brew anyway?";
    std::string text;
    const bool error = _controller->getWarnings().hasError();
    if (_shown != Question::Warnings) {
        _askedOffTarget = boiler.offTarget; // what the question was raised for
        _askedError = error;
    } else if (_askedOffTarget && !boiler.offTarget && !_askedError) {
        // Its only reason has gone: the boiler reached the drink's temperature while it asked.
        _controller->cancelBrewConfirm();
        return;
    }
    _offTarget = boiler.offTarget;
    if (_offTarget) {
        const int shot = wholeDegrees(_controller->getProfileManager()->getSelectedProfile().temperature);
        const int now = _ui->barDegrees();
        char buf[96];
        std::snprintf(buf, sizeof(buf), "The boiler isn't at %d\xC2\xB0 yet", shot);
        title = buf;
        std::snprintf(buf, sizeof(buf), "Boiler %d\xC2\xB0, this drink %d\xC2\xB0.", now, shot);
        text = buf;
    }
    if (!_offTarget || error) {
        if (!text.empty())
            text += "\n";
        text += _controller->getWarnings().getLabels().c_str();
    }
    if (title != _warningsTitle || text != _warnings) {
        _warningsTitle = title;
        _warnings = text;
        if (_shown == Question::Warnings)
            show(Question::Warnings); // it changed while it showed
    }
}

void DrinksAsk::loop() {
    const guard_view::GuardView boiler = guard_view::guardView(_controller);
    const uint8_t result = static_cast<uint8_t>(boiler.result);
    // The module keeps how the cooling ended for a while; OK hides it here until another cooling ends.
    if (result == 0 || boiler.cooling == guard_view::GuardView::Cooling::Running)
        _resultSeen = false;
    if (result != _result) {
        _result = result;
        _resultSeen = false;
        if (_shown == Question::Cooled && result != 0)
            show(Question::Cooled);
    }
    Question want = Question::None;
    if (_ui->isBrewConfirmVisible()) {
        want = Question::Warnings;
        wordWarnings();
    } else if (DrinksPlugin::instance().askingAboutCooling()) {
        want = Question::Cool;
        // Short (Petr, 2026-12-24): what to do, the boiler now, and where it stops.
        char buf[96];
        std::snprintf(buf, sizeof(buf), "Open the steam wand slowly into a jug.\nBoiler %d\xC2\xB0, it stops at %d\xC2\xB0.",
                      _ui->barDegrees(), wholeDegrees(_controller->getProfileManager()->getSelectedProfile().temperature));
        if (_coolText != buf) {
            _coolText = buf;
            if (_shown == want)
                show(want);
        }
    } else if (_result != 0 && !_resultSeen && boiler.cooling != guard_view::GuardView::Cooling::Running) {
        want = Question::Cooled;
    } else if (DrinksPlugin::instance().askingAboutGroup()) {
        want = Question::Group;
        char buf[64];
        const int target = wholeDegrees(_controller->getProfileManager()->getSelectedProfile().temperature);
        if (_groupText != groupText(group_view::groupView(_controller), target, buf, sizeof(buf))) {
            _groupText = buf; // the estimate and the countdown move while it asks
            if (_shown == want)
                show(want);
        }
    }
    if (want != _shown)
        show(want);
}

void DrinksAsk::onButton(lv_event_t *e) {
    auto *self = static_cast<DrinksAsk *>(lv_event_get_user_data(e));
    const bool yes = lv_obj_get_user_data(lv_event_get_current_target(e)) != nullptr;
    if (yes && restedTouch())
        return;
    switch (self->_shown) {
    case Question::Warnings:
        // As upstream's warning dialog answers.
        if (yes)
            action_on_warning_ignore(e);
        else
            action_on_warning_back(e);
        break;
    case Question::Cool:
        if (yes)
            DrinksPlugin::instance().coolNow();
        else
            DrinksPlugin::instance().dontCool();
        break;
    case Question::Cooled:
        self->_resultSeen = true;
        break;
    default:
        if (yes)
            DrinksPlugin::instance().brewNow();
        else
            DrinksPlugin::instance().dontBrew();
        break;
    }
    self->loop();
}

#endif // GM_DRINKS
