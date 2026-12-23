#include "DrinksHome.h"

#include "DrinksAssets.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <display/core/Controller.h>
#include <display/core/constants.h>
#include <display/ui/default/DefaultUI.h>

#ifndef GM_WARM_HOLD_MS
#define GM_WARM_HOLD_MS warm_up::kHoldMs
#endif

namespace {

// Below upstream's status bar, which stays visible: its temperature, warnings, Wi-Fi and clock.
constexpr int kTop = 26;
constexpr int kWidth = 536;
constexpr int kHeight = 240 - kTop;
constexpr int kPerPage = 4;
constexpr int kSwipeMinPx = 30; // further than this between press and release, a touch on a drink is a swipe
constexpr int kButtonD = 84;
constexpr int kColumnX[kPerPage] = {67, 201, 335, 469};
// Centre lines, in the home's own coordinates (the screen's minus kTop).
constexpr int kButtonY = 104 - kTop;
constexpr int kNameY = 162 - kTop;
constexpr int kSubY = 180 - kTop;
constexpr int kDotsY = 230 - kTop;
constexpr uint32_t kUpdateMs = 250;

const lv_color_t kCream = lv_color_hex(0xFFF4E6);
const lv_color_t kCold = lv_color_hex(0x6E9BFF);
const lv_color_t kHot = lv_color_hex(0xFFB054);

lv_color_t mix(lv_color_t a, lv_color_t b, float f) {
    const uint8_t mixB = static_cast<uint8_t>(f * 255.0f + 0.5f);
    return lv_color_mix(b, a, mixB);
}

lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    return obj;
}

lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    return l;
}

void centreAt(lv_obj_t *obj, int x, int y) {
    lv_obj_align(obj, LV_ALIGN_TOP_LEFT, x - lv_obj_get_width(obj) / 2, y - lv_obj_get_height(obj) / 2);
}

lv_obj_t *circle(lv_obj_t *parent, int d, int x, int y) {
    lv_obj_t *c = plain(parent);
    lv_obj_set_size(c, d, d);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(c, x - d / 2, y - d / 2);
    return c;
}

std::string weightText(const drinks::Drink &d, const Profile *profile) {
    char buf[64];
    const std::string name = profile ? std::string(profile->label.c_str()) : std::string();
    if (d.weightG > 0.0f)
        std::snprintf(buf, sizeof(buf), "%.0f g \xC2\xB7 %s", d.weightG, name.c_str());
    else
        std::snprintf(buf, sizeof(buf), "%s", name.c_str());
    return buf;
}

} // namespace

DrinksHome::DrinksHome(Controller *controller, DefaultUI *ui) : _controller(controller), _ui(ui), _warm(GM_WARM_HOLD_MS) {}

void DrinksHome::init() {
    _root = plain(lv_layer_top());
    lv_obj_set_size(_root, kWidth, kHeight);
    lv_obj_set_pos(_root, 0, kTop);
    lv_obj_set_style_bg_color(_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(_root, onRootEvent, LV_EVENT_ALL, this);

    buildNumberView();
    _drinksView = plain(_root);
    lv_obj_set_size(_drinksView, kWidth, kHeight);

    // Above everything it colours: white becomes the gradient, black stays black.
    _tint = plain(_root);
    lv_obj_set_size(_tint, kWidth, kHeight);
    lv_obj_clear_flag(_tint, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(_tint, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_grad_dir(_tint, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_blend_mode(_tint, LV_BLEND_MODE_MULTIPLY, 0);

    // Cream, above the tint.
    _numberSub = label(_root, &drinks_font_text_16, kCream);
    lv_obj_set_width(_numberSub, kWidth);
    lv_obj_set_style_text_align(_numberSub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(_numberSub, LV_ALIGN_TOP_MID, 0, 196 - kTop - 10);
    _dots = plain(_root);
    lv_obj_set_size(_dots, kWidth, 8);
    lv_obj_set_pos(_dots, 0, kDotsY - 4);

    buildSheet();
    lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
}

void DrinksHome::buildNumberView() {
    _numberView = plain(_root);
    lv_obj_set_size(_numberView, kWidth, kHeight);
    _number = label(_numberView, &drinks_font_number_150, lv_color_white());
    lv_obj_set_style_text_letter_space(_number, -6, 0);
    lv_obj_align(_number, LV_ALIGN_TOP_MID, 0, 12);

    _barTrack = plain(_numberView);
    lv_obj_set_size(_barTrack, 300, 5);
    lv_obj_set_style_radius(_barTrack, 3, 0);
    lv_obj_set_style_bg_color(_barTrack, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(_barTrack, 42, 0);
    lv_obj_set_pos(_barTrack, 118, 214 - kTop);
    _bar = plain(_barTrack);
    lv_obj_set_height(_bar, 5);
    lv_obj_set_style_radius(_bar, 3, 0);
    lv_obj_set_style_bg_color(_bar, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(_bar, LV_OPA_COVER, 0);
}

void DrinksHome::buildSheet() {
    // Swipe down: status and quick actions, over the whole home.
    _sheet = plain(_root);
    lv_obj_set_size(_sheet, kWidth, kHeight);
    lv_obj_set_style_bg_color(_sheet, lv_color_hex(0x0A0E14), 0);
    lv_obj_set_style_bg_opa(_sheet, LV_OPA_COVER, 0);
    lv_obj_add_flag(_sheet, LV_OBJ_FLAG_CLICKABLE);
    struct Action {
        const char *symbol;
        const char *name;
    };
    static const Action actions[] = {
        {LV_SYMBOL_POWER, "Standby"}, {LV_SYMBOL_REFRESH, "Flush"}, {LV_SYMBOL_UP, "Steam"}, {LV_SYMBOL_TINT, "Water"}};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = circle(_sheet, 60, kColumnX[i], 92 - kTop + 24);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, kCream, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(b, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        // Flush takes both: a hold-to-flush starts on press, a timed one on the click (onSheetButton picks).
        lv_obj_add_event_cb(b, onSheetButton, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(b, onSheetButton, LV_EVENT_PRESSED, this);
        lv_obj_t *s = label(b, &lv_font_montserrat_24, kCream);
        lv_label_set_text(s, actions[i].symbol);
        lv_obj_center(s);
        lv_obj_t *n = label(_sheet, &drinks_font_text_14, kCream);
        lv_label_set_text(n, actions[i].name);
        lv_obj_update_layout(n);
        centreAt(n, kColumnX[i], 162 - kTop + 8);
    }
    lv_obj_t *hint = label(_sheet, &drinks_font_text_14, lv_color_hex(0x8A8F99));
    lv_label_set_text(hint, "Swipe up to close");
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_obj_add_flag(_sheet, LV_OBJ_FLAG_HIDDEN);
}

bool DrinksHome::shouldShow(ScreensEnum current, ScreensEnum target) const {
    return current == SCREEN_ID_BREW_SCREEN && target == SCREEN_ID_BREW_SCREEN && _controller->getMode() == MODE_BREW &&
           !_controller->isActive() && !_controller->isErrorState() && !_ui->isBrewConfirmVisible() &&
           _controller->getDrinkStore() != nullptr;
}

void DrinksHome::loop(ScreensEnum current, ScreensEnum target) {
    if (_root == nullptr)
        return;
    const uint32_t now = lv_tick_get();
    if (_controller->getMode() == MODE_STANDBY)
        _warm.reset();
    const bool show = shouldShow(current, target);
    if (show != _visible) {
        _visible = show;
        if (show) {
            lv_obj_clear_flag(_root, LV_OBJ_FLAG_HIDDEN);
            _touched = false;
            showSheet(Sheet::None);
            _lastUpdateMs = now - kUpdateMs;
        } else {
            lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (now - _lastUpdateMs >= kUpdateMs) {
        _lastUpdateMs = now;
        _warm.update(now, _controller->getCurrentTemp(), _controller->getTargetTemp());
        if (_visible)
            update(now);
    }
}

void DrinksHome::setTint(lv_color_t top, lv_color_t bottom) {
    if (lv_color_to32(top) == lv_color_to32(_tintTop) && lv_color_to32(bottom) == lv_color_to32(_tintBottom))
        return;
    _tintTop = top;
    _tintBottom = bottom;
    lv_obj_set_style_bg_color(_tint, top, 0);
    lv_obj_set_style_bg_grad_color(_tint, bottom, 0);
}

void DrinksHome::update(uint32_t now) {
    const float temp = _controller->getCurrentTemp();
    const float target = _controller->getTargetTemp();
    const bool warm = _warm.warm();
    const bool number = warm_up::showNumber(warm, now, _lastTouchMs, _touched);
    if (number != _showingNumber) {
        _showingNumber = number;
        if (number)
            showSheet(Sheet::None);
    }
    if (number) {
        lv_obj_clear_flag(_numberView, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(_numberSub, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(_drinksView, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(_dots, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(_numberView, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(_numberSub, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(_drinksView, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(_dots, LV_OBJ_FLAG_HIDDEN);
    }

    if (warm) {
        setTint(kCream, kCream);
    } else {
        const lv_color_t c = mix(kCold, kHot, warm_up::colourFraction(temp, target));
        setTint(mix(c, lv_color_white(), 0.22f), mix(c, lv_color_black(), 0.30f));
    }

    if (number) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", static_cast<int>(temp + 0.5f));
        lv_label_set_text(_number, buf);
        lv_obj_set_width(_bar, static_cast<lv_coord_t>(300.0f * _warm.progress(now)));
        if (_warm.phase() == warm_up::Phase::Holding) {
            const uint32_t s = (_warm.remainingMs(now) + 999) / 1000;
            std::snprintf(buf, sizeof(buf), "Group warming \xC2\xB7 %u:%02u left", static_cast<unsigned>(s / 60),
                          static_cast<unsigned>(s % 60));
        } else {
            drinks::Drink d;
            const bool has = _controller->getDrinkStore()->selected(d);
            std::snprintf(buf, sizeof(buf), "Heating for %s \xC2\xB7 %d\xC2\xB0", has ? d.name.c_str() : "brew",
                          static_cast<int>(target + 0.5f));
        }
        lv_label_set_text(_numberSub, buf);
        return;
    }
    rebuildDrinks();
}

void DrinksHome::rebuildDrinks() {
    DrinkStore *store = _controller->getDrinkStore();
    std::vector<drinks::Drink> list = store->list();
    drinks::Drink sel;
    const std::string selectedId = store->selected(sel) ? sel.id : std::string();
    const int pages = list.empty() ? 1 : static_cast<int>((list.size() + kPerPage - 1) / kPerPage);
    if (_page >= pages)
        _page = pages - 1;
    std::string key = std::to_string(_page) + "|" + selectedId;
    for (const auto &d : list)
        key += "|" + d.id + "," + d.name + "," + drinks::iconName(d.icon) + "," + std::to_string(d.weightG) + "," + d.profileId +
               "," + drinks::afterName(d.after);
    if (key == _shownKey && !_profilesChanged.exchange(false))
        return;
    _shownKey = key;
    _drinks = list;
    _selectedId = selectedId;

    lv_obj_clean(_drinksView);
    for (int slot = 0; slot < kPerPage; slot++) {
        const size_t i = static_cast<size_t>(_page * kPerPage + slot);
        if (i >= _drinks.size())
            break;
        const drinks::Drink &d = _drinks[i];
        Profile profile;
        const bool hasProfile = _controller->getProfileManager()->loadProfile(String(d.profileId.c_str()), profile);
        const float profileWeight = hasProfile && profile.isVolumetric() ? profile.getTotalVolume() : 0.0f;
        const bool selected = d.id == _selectedId;
        const int x = kColumnX[slot];
        auto badgeAt = [&](int bx, int by) { // a badge overlaps the button's edge, so a tap on it is a tap on the drink
            lv_obj_t *badge = circle(_drinksView, 26, bx, by);
            lv_obj_set_user_data(badge, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
            lv_obj_add_event_cb(badge, onDrinkEvent, LV_EVENT_ALL, this);
            return badge;
        };

        lv_obj_t *b = circle(_drinksView, kButtonD, x, kButtonY);
        lv_obj_set_style_border_width(b, 3, 0);
        lv_obj_set_style_border_color(b, lv_color_white(), 0);
        lv_obj_set_style_bg_color(b, lv_color_white(), 0);
        lv_obj_set_style_bg_opa(b, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(b, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        lv_obj_add_event_cb(b, onDrinkEvent, LV_EVENT_ALL, this);
        lv_obj_t *img = lv_img_create(b);
        lv_img_set_src(img, drinkIconImage(drinks::iconFor(d, profileWeight)));
        lv_obj_set_style_img_recolor(img, selected ? lv_color_black() : lv_color_white(), 0);
        lv_obj_set_style_img_recolor_opa(img, LV_OPA_COVER, 0);
        lv_obj_add_flag(img, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_center(img);

        if (d.after == drinks::AfterShot::Steam) { // steam afterwards: a puff at the top right
            lv_obj_t *badge = badgeAt(x + 33, kButtonY - 31);
            lv_obj_set_style_bg_color(badge, lv_color_white(), 0);
            lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(badge, 2, 0);
            lv_obj_set_style_border_color(badge, lv_color_black(), 0);
            lv_obj_t *puff = lv_img_create(badge);
            lv_img_set_src(puff, &drinks_icon_puff);
            lv_obj_set_style_img_recolor(puff, lv_color_black(), 0);
            lv_obj_set_style_img_recolor_opa(puff, LV_OPA_COVER, 0);
            lv_obj_center(puff);
        }
        if (selected) { // a second tap starts it
            lv_obj_t *badge = badgeAt(x + 33, kButtonY + 31);
            lv_obj_set_style_bg_color(badge, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(badge, 2, 0);
            lv_obj_set_style_border_color(badge, lv_color_white(), 0);
            lv_obj_t *play = label(badge, &lv_font_montserrat_14, lv_color_white());
            lv_label_set_text(play, LV_SYMBOL_PLAY);
            lv_obj_align(play, LV_ALIGN_CENTER, 1, 0);
        }

        lv_obj_t *name = label(_drinksView, &drinks_font_text_16, lv_color_white());
        lv_label_set_text(name, d.name.c_str());
        lv_obj_set_width(name, 130);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(name, x - 65, kNameY - 10);
        lv_obj_t *sub = label(_drinksView, &drinks_font_text_14, lv_color_white());
        lv_label_set_text(sub, weightText(d, hasProfile ? &profile : nullptr).c_str());
        lv_obj_set_width(sub, 128);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_opa(sub, 205, 0);
        lv_obj_set_pos(sub, x - 64, kSubY - 9);
    }

    lv_obj_clean(_dots);
    for (int p = 0; pages > 1 && p < pages; p++) {
        lv_obj_t *dot = circle(_dots, 7, kWidth / 2 + (p * 2 - (pages - 1)) * 7, 4);
        lv_obj_set_style_bg_color(dot, kCream, 0);
        lv_obj_set_style_bg_opa(dot, p == _page ? LV_OPA_COVER : 100, 0);
    }
}

void DrinksHome::showSheet(Sheet sheet) {
    _sheetShown = sheet;
    if (sheet == Sheet::Status) {
        lv_obj_clear_flag(_sheet, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(_sheet);
    } else {
        lv_obj_add_flag(_sheet, LV_OBJ_FLAG_HIDDEN);
    }
}

void DrinksHome::touch() {
    _touched = true;
    _lastTouchMs = lv_tick_get();
}

void DrinksHome::onDrinkTapped(size_t index) {
    touch();
    if (index >= _drinks.size())
        return;
    const drinks::Drink &d = _drinks[index];
    const bool start = d.id == _selectedId; // the second tap starts it
    // Applied on every tap: the profile may have been changed elsewhere since, or the drink never applied after a start.
    if (!_controller->selectDrink(d.id))
        return; // its profile is gone: brewing now would brew another
    if (start) {
        _controller->activate();
        return;
    }
    rebuildDrinks();
}

void DrinksHome::onGesture(lv_dir_t dir) {
    touch();
    if (_sheetShown != Sheet::None) {
        if (dir == LV_DIR_TOP)
            showSheet(Sheet::None);
        return;
    }
    if (dir == LV_DIR_TOP) {
        _ui->changeScreen(SCREEN_ID_MENU_SCREEN_NEW);
    } else if (dir == LV_DIR_BOTTOM) {
        showSheet(Sheet::Status);
    } else if (!_showingNumber && (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT)) {
        const int pages = _drinks.empty() ? 1 : static_cast<int>((_drinks.size() + kPerPage - 1) / kPerPage);
        const int next = _page + (dir == LV_DIR_LEFT ? 1 : -1);
        if (next >= 0 && next < pages) {
            _page = next;
            rebuildDrinks();
        }
    }
    update(lv_tick_get());
}

void DrinksHome::onRootEvent(lv_event_t *e) {
    auto *self = static_cast<DrinksHome *>(lv_event_get_user_data(e));
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_GESTURE) {
        lv_indev_wait_release(lv_indev_get_act()); // no click on the drink the swipe started on
        self->onGesture(lv_indev_get_gesture_dir(lv_indev_get_act()));
    } else if (code == LV_EVENT_CLICKED && self->_showingNumber) {
        self->touch(); // a tap on the number shows the drinks
        self->update(lv_tick_get());
    }
}

void DrinksHome::onDrinkEvent(lv_event_t *e) {
    auto *self = static_cast<DrinksHome *>(lv_event_get_user_data(e));
    const lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_get_act();
    if (code == LV_EVENT_PRESSED && indev != nullptr) {
        lv_indev_get_point(indev, &self->_pressPoint);
        return;
    }
    if (code != LV_EVENT_CLICKED || self->takeSwipe())
        return;
    auto *target = lv_event_get_current_target(e);
    self->onDrinkTapped(static_cast<size_t>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(target))));
}

bool DrinksHome::takeSwipe() {
    // A slow swipe sends no gesture and can end in a click on the button it started on: it is the swipe, never a tap.
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t at = _pressPoint;
    if (indev != nullptr)
        lv_indev_get_point(indev, &at);
    const int dx = at.x - _pressPoint.x;
    const int dy = at.y - _pressPoint.y;
    if (std::abs(dx) <= kSwipeMinPx && std::abs(dy) <= kSwipeMinPx)
        return false;
    onGesture(std::abs(dx) > std::abs(dy) ? (dx < 0 ? LV_DIR_LEFT : LV_DIR_RIGHT) : (dy < 0 ? LV_DIR_TOP : LV_DIR_BOTTOM));
    return true;
}

void DrinksHome::onSheetButton(lv_event_t *e) {
    auto *self = static_cast<DrinksHome *>(lv_event_get_user_data(e));
    const int action = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_current_target(e))));
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        if (lv_indev_get_act() != nullptr)
            lv_indev_get_point(lv_indev_get_act(), &self->_pressPoint);
        // Read once per touch: a save from the web between press and click must not move the flush to the other.
        self->_flushHeld = self->_controller->getSettings().getFlushDuration() == 0;
    }
    if (code == LV_EVENT_CLICKED && self->takeSwipe())
        return;
    if (action != 1 && code != LV_EVENT_CLICKED)
        return;
    if (action == 1) {
        // Held: the pump runs while the finger is down, so it starts on press. Timed: on the click, so that a swipe
        // that starts on Flush (to close the sheet) starts nothing.
        if (code != (self->_flushHeld ? LV_EVENT_PRESSED : LV_EVENT_CLICKED))
            return;
    }
    self->showSheet(Sheet::None);
    switch (action) {
    case 0:
        self->_controller->activateStandby();
        break;
    case 1:
        self->_controller->onFlush();
        // As upstream's flush button: always, since the release ends only a held flush, whichever onFlush() started.
        self->_ui->onTouchFlushStart();
        break;
    case 2:
        self->_controller->setMode(MODE_STEAM);
        break;
    default:
        self->_controller->setMode(MODE_WATER);
        break;
    }
}
