// Built only with the drinks UI: the wide envs without it compile this folder too.
#if defined(GM_DRINKS)

#include "DrinksHome.h"

#include "DrinksAssets.h"
#include "DrinksRest.h"
#include "DrinksWidgets.h"
#ifdef GM_BREW_GUARD
#include <BrewGuard.h>
#endif

#include <DescalePlan.h>
#include <DrinksGrind.h>
#include <WiFi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <display/core/Controller.h>
#include <display/core/ProfileManager.h>
#include <display/core/constants.h>
#include <display/core/process/BrewProcess.h>
#include <display/core/system_profiles.h>
#include <display/ui/default/DefaultUI.h>
#include <utility>

namespace {

using namespace drinks_ui;

// A held flush starts once the press has stayed this long within kFlushStillPx: a slow swipe from Flush moves more in
// that time. Once it runs, a finger that moves past kFlushSlopPx is a swipe after all, and stops it.
constexpr uint32_t kFlushHoldMs = 300;
constexpr int kFlushStillPx = 8;
constexpr int kFlushSlopPx = 12;
constexpr int kSwipeMinPx = 30; // further than this between press and release, a touch on a drink is a swipe
constexpr int kColumnW = kWidth / 4;
// Centre lines, in the home's own coordinates (the screen's minus kTop).
// The home's drink buttons: larger than the other screens' round buttons, and higher, into the room under the status bar.
constexpr int kDrinkD = 112;
constexpr int kDrinkY = 100 - kTop;
constexpr int kCaptionTop = 164 - kTop; // the drink's name, up to three lines down from here, clear of the ring
constexpr int kStripH = kHeight;        // to the bottom: a three-line name reaches y 227
constexpr int kBarIconsX = 177;         // the status bar's row of icons and the clock, 300 wide
constexpr int kDotsY = 216 - kTop;
constexpr int kHintY = 231 - kTop;
// The sheet's row scrolls as the drinks do, so that it can hold any number of buttons (#592). They are smaller and closer
// together, so that the drinks stay what counts (Petr, 2026-12-30).
constexpr int kSheetInView = 5;
constexpr int kSheetColumnW = kWidth / kSheetInView;
constexpr int kSheetButtonD = 76;
constexpr int kSheetTouchPx = 12; // a touch this far outside a button still counts
constexpr int kSheetButtonY = 104 - kTop;
constexpr int kSheetNameTop = 152 - kTop;
constexpr int kSheetRowH = 196 - kTop; // the dots and the arrow stay below it
constexpr int kBarX = 118;
constexpr int kBarW = 300;
constexpr int kBarY = 222 - kTop;
constexpr int kPillY = 192 - kTop; // BOOST or COOLING, clear of the number above and the bar below
constexpr uint32_t kFadeMs = 600;
constexpr uint32_t kUpdateMs = 250;
constexpr uint32_t kSwipesOverMs = 3000; // what takes long to draw waits this long for another swipe
constexpr int kInkSteps = 16;
constexpr int kTintSteps = 40;
constexpr int kActionDescale = 4;
constexpr int kActionGrind = 5; // shows only with a grinder set up
constexpr int kActionBackflush = 6;
constexpr int kActionWifi = 7;

const lv_color_t kCream = cream();
const lv_color_t kCold = lv_color_hex(0x6E9BFF);
const lv_color_t kHot = lv_color_hex(0xFFB054);
const lv_color_t kHottest = lv_color_hex(0xD03A12); // a boost's peak
const lv_color_t kSheetColour = lv_color_hex(0x0A0E14);
const lv_color_t kWifiOff = lv_color_hex(0xFF3B30);
const lv_color_t kWifiOwn = lv_color_hex(0x4DA3FF);

enum class WifiSign { None, Off, Own }; // Own: the display's own Wi-Fi is on and can be joined

// The first icon of a status bar's row, where the EEZ screens show the Wi-Fi while it is connected.
void showWifiSign(lv_obj_t *row, WifiSign sign) {
    static int marker; // tells our icon from the EEZ one
    lv_obj_t *icon = lv_obj_get_child(row, 0);
    if (lv_obj_get_user_data(icon) != &marker) {
        if (sign == WifiSign::None)
            return;
        icon = lv_img_create(row);
        lv_obj_set_user_data(icon, &marker);
        lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, 0);
        lv_obj_move_to_index(icon, 0);
    }
    setHidden(icon, sign == WifiSign::None);
    const void *src = sign == WifiSign::Own ? &img_wifi_20x20 : &drinks_icon_wifi_off;
    if (sign == WifiSign::None || lv_img_get_src(icon) == src)
        return;
    lv_img_set_src(icon, src);
    lv_obj_set_style_img_recolor(icon, sign == WifiSign::Own ? kWifiOwn : kWifiOff, 0);
}

} // namespace

DrinksHome::DrinksHome(Controller *controller, DefaultUI *ui) : _controller(controller), _ui(ui) {}

void DrinksHome::creamThemes() {
    // The dark themes' text and icons, which the status bar has from the EEZ screens, in the drinks' colours. The Light
    // theme writes dark on a light bar and stays.
    constexpr int kText = 0, kSecondText = 3;
    for (const int theme : {0, 2}) {
        theme_colors[theme][kText] = lv_color_to32(cream());
        theme_colors[theme][kSecondText] = lv_color_to32(creamMuted());
    }
}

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
    _groupHint = groupHint();
    DrinksRow::Events events;
    events.touched = [this] { touch(); };
    events.moved = [this] { changed(); };
    events.beforePicture = [this] { endFade(); }; // a finger did not wait for it, and the picture would stay as dark
    events.onPicture = [this](int column, int, lv_event_code_t code) {
        if (code == LV_EVENT_PRESSED && lv_indev_get_act() != nullptr)
            lv_indev_get_point(lv_indev_get_act(), &_pressPoint);
        if (code == LV_EVENT_CLICKED && !takeSwipe() && column >= 0 && column < static_cast<int>(_drinks.size()))
            onDrinkTapped(static_cast<size_t>(column));
    };
    _row.create(_drinksView, _ui, kStripH, kColumnW, lv_color_black(), std::move(events));
    // A swipe down opens the sheet (standby, flush, steam, water, grind, backflush, descale, Wi-Fi).
    // Its arrow sits in the status bar (Petr, 2026-12-24), right of the bar's hint and clear of the icons; the bar is
    // above this overlay, so the arrow is on the top layer itself and shows only with the drinks.
    _downArrow = label(lv_layer_top(), &lv_font_montserrat_14, creamHint());
    lv_label_set_text(_downArrow, LV_SYMBOL_DOWN);
    lv_obj_update_layout(_downArrow);
    lv_obj_set_pos(_downArrow, kDownArrowX - lv_obj_get_width(_downArrow) / 2, (kTop - lv_obj_get_height(_downArrow)) / 2);
    lv_obj_add_flag(_downArrow, LV_OBJ_FLAG_HIDDEN);

    // Above everything it colours: white becomes the gradient, black stays black.
    _tint.create(_root);
    lv_obj_set_size(_tint.obj(), kWidth, kHeight);

    buildSheet();
    lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
    // Upstream's status bar stays above the drinks, on its own screen: a swipe down that starts on it, as one from the
    // panel's top edge does, would reach that screen. This lies over the whole bar, with nothing drawn, and passes the
    // swipe to the drinks.
    _topEdge = plain(lv_layer_top());
    lv_obj_set_size(_topEdge, kWidth, kTop);
    lv_obj_set_pos(_topEdge, 0, 0);
    lv_obj_clear_flag(_topEdge, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_flag(_topEdge, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(_topEdge, onTopEdge, LV_EVENT_GESTURE, this);
}

void DrinksHome::buildNumberView() {
    _numberView = plain(_root);
    lv_obj_set_size(_numberView, kWidth, kHeight);
    _number = label(_numberView, &drinks_font_number_190, lv_color_white());
    lv_obj_set_style_text_letter_space(_number, -8, 0);
    lv_obj_align(_number, LV_ALIGN_TOP_MID, 0, 4); // high enough to leave the pill a gap under it

    _barTrack = plain(_numberView);
    lv_obj_set_size(_barTrack, kBarW, 6);
    lv_obj_set_style_radius(_barTrack, 3, 0);
    lv_obj_set_style_bg_color(_barTrack, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(_barTrack, 42, 0);
    lv_obj_set_pos(_barTrack, kBarX, kBarY - 3);
    _bar = plain(_barTrack);
    lv_obj_set_height(_bar, 6);
    lv_obj_set_style_radius(_bar, 3, 0);
    lv_obj_set_style_bg_color(_bar, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(_bar, LV_OPA_COVER, 0);
    // Where the bar is heading: the target, at its end; while the group warms, its time left at the start.
    _numberTarget = label(_numberView, &drinks_font_value_34, lv_color_white());
    _numberLeft = label(_numberView, &drinks_font_text_24, lv_color_white());
    // BOOST, or COOLING on its way back down: white with black letters, so the tint gives it the number's colour.
    _numberPill = plain(_numberView);
    lv_obj_set_style_radius(_numberPill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(_numberPill, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(_numberPill, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(_numberPill, 12, 0);
    lv_obj_set_style_pad_ver(_numberPill, 2, 0);
    lv_obj_set_size(_numberPill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    _numberPillText = label(_numberPill, &drinks_font_text_16, lv_color_black());
    lv_obj_add_flag(_numberPill, LV_OBJ_FLAG_HIDDEN);
}

void DrinksHome::buildSheet() {
    // Swipe down: status and quick actions, over the whole home.
    _sheet = plain(_root);
    lv_obj_set_size(_sheet, kWidth, kHeight);
    lv_obj_set_style_bg_color(_sheet, kSheetColour, 0);
    lv_obj_set_style_bg_opa(_sheet, LV_OPA_COVER, 0);
    lv_obj_add_flag(_sheet, LV_OBJ_FLAG_CLICKABLE);
    DrinksRow::Events events;
    events.touched = [this] { touch(); };
    events.moved = [this] { updateDots(); };
    events.onPicture = [this](int column, int x, lv_event_code_t code) { onSheetPicture(column, x, code); };
    _sheetRow.create(_sheet, _ui, kSheetRowH, kSheetColumnW, kSheetColour, std::move(events));
    _dots = plain(_sheet);
    lv_obj_set_size(_dots, kWidth, 8);
    lv_obj_set_pos(_dots, 0, kDotsY - 4);
    struct Action {
        const char *symbol;
        const char *name;
    };
    static const Action actions[kSheetActions] = {
        {LV_SYMBOL_POWER, "Standby"},   {LV_SYMBOL_REFRESH, "Flush"},  {LV_SYMBOL_UP, "Steam"},       {LV_SYMBOL_TINT, "Water"},
        {LV_SYMBOL_SHUFFLE, "Descale"}, {LV_SYMBOL_SETTINGS, "Grind"}, {LV_SYMBOL_LOOP, "Backflush"}, {LV_SYMBOL_WIFI, "Wi-Fi"}};
    for (int i = 0; i < kSheetActions; i++) {
        lv_obj_t *b =
            circle(_sheetRow.content(), kSheetButtonD, kSheetColumnW / 2, kSheetButtonY); // placed by placeSheetActions()
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, kCream, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(b, kSheetTouchPx);
        lv_obj_set_user_data(b, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        // Flush takes all three: a held flush starts on PRESSING once the press has stayed still (stillHeld()), a
        // timed one on the click (onSheetButton picks).
        lv_obj_add_event_cb(b, onSheetButton, LV_EVENT_CLICKED, this);
        lv_obj_add_event_cb(b, onSheetButton, LV_EVENT_PRESSED, this);
        lv_obj_add_event_cb(b, onSheetButton, LV_EVENT_PRESSING, this);
        lv_obj_t *s = label(b, &lv_font_montserrat_24, kCream);
        lv_label_set_text(s, actions[i].symbol);
        lv_obj_center(s);
        lv_obj_t *n = label(_sheetRow.content(), &drinks_font_text_16, kCream);
        lv_obj_set_width(n, kSheetColumnW);
        lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(n, actions[i].name);
        _sheetButtons[i] = b;
        _sheetNames[i] = n;
    }
    placeSheetActions();
    // Swipe up closes it: the same arrow as on the drinks.
    lv_obj_t *up = label(_sheet, &lv_font_montserrat_14, creamHint());
    lv_label_set_text(up, LV_SYMBOL_UP);
    lv_obj_update_layout(up);
    centreAt(up, kWidth / 2, kHintY);
    lv_obj_add_flag(_sheet, LV_OBJ_FLAG_HIDDEN);
    buildAsk();
}

void DrinksHome::placeSheetActions() {
    // Along one row: Grind beside the other modes when a grinder is set up, then the cleaning programs, the Wi-Fi last.
    static const int order[kSheetActions] = {0, 1, 2, 3, kActionGrind, kActionBackflush, kActionDescale, kActionWifi};
    const bool grind = drinks::grindAvailable(_controller);
    if (grind == _sheetHasGrind && _sheetPlaced)
        return;
    _sheetHasGrind = grind;
    _sheetPlaced = true;
    _sheetColumns.clear();
    for (int action : order) {
        const bool shown = action != kActionGrind || grind;
        setHidden(_sheetButtons[action], !shown);
        setHidden(_sheetNames[action], !shown);
        if (!shown)
            continue;
        const int left = static_cast<int>(_sheetColumns.size()) * kSheetColumnW;
        lv_obj_set_pos(_sheetButtons[action], left + (kSheetColumnW - kSheetButtonD) / 2, kSheetButtonY - kSheetButtonD / 2);
        lv_obj_set_pos(_sheetNames[action], left, kSheetNameTop);
        _sheetColumns.push_back(action);
    }
    _sheetRow.setColumns(static_cast<int>(_sheetColumns.size()));
    _sheetRow.layOut();
    updateDots();
    changed();
}

void DrinksHome::buildAsk() {
    // The cleaning programs' questions: before a backflush, and before a descale, its rinse and after it. Left ends it,
    // right goes on.
    _ask = plain(_root);
    lv_obj_set_size(_ask, kWidth, kHeight);
    lv_obj_set_style_bg_color(_ask, lv_color_hex(0x0A0E14), 0);
    lv_obj_set_style_bg_opa(_ask, LV_OPA_COVER, 0);
    lv_obj_add_flag(_ask, LV_OBJ_FLAG_CLICKABLE);
    _askTitle = label(_ask, &drinks_font_text_24, kCream);
    _askText = label(_ask, &drinks_font_text_20, creamMuted());
    lv_obj_set_width(_askText, 500);
    lv_obj_set_style_text_align(_askText, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(_askText, LV_LABEL_LONG_WRAP);
    auto button = [&](int x, bool filled, lv_obj_t **text) {
        lv_obj_t *b = plain(_ask);
        lv_obj_set_size(b, 150, 48);
        lv_obj_set_pos(b, x - 75, 186 - kTop - 24);
        lv_obj_set_style_radius(b, 24, 0);
        lv_obj_set_style_border_width(b, 2, 0);
        lv_obj_set_style_border_color(b, kCream, 0);
        lv_obj_set_style_bg_color(b, kCream, 0);
        lv_obj_set_style_bg_opa(b, filled ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        *text = label(b, &drinks_font_text_20, filled ? lv_color_black() : kCream);
        lv_obj_center(*text);
        lv_obj_add_event_cb(b, onAskButton, LV_EVENT_PRESSED, this);
        return b;
    };
    lv_obj_add_event_cb(button(kWidth / 2 - 90, false, &_askLeft), onAskButton, LV_EVENT_CLICKED, this);
    _askGo = button(kWidth / 2 + 90, true, &_askRight);
    lv_obj_set_user_data(_askGo, reinterpret_cast<void *>(1));
    lv_obj_add_event_cb(_askGo, onAskButton, LV_EVENT_CLICKED, this);
    lv_obj_add_flag(_ask, LV_OBJ_FLAG_HIDDEN);
    askDescale(Cleaning::None);
}

void DrinksHome::askDescale(Cleaning stage) {
    const int tank = descale_plan::clampTank(_controller->getSettings().getTankMl());
    char text[128];
    const char *title, *left, *right;
    if (stage == Cleaning::AskRinse) {
        title = _descaleStopped ? "Rinse" : "Descaler done";
        std::snprintf(text, sizeof(text), "Rinse the tank, fill it with water.\nEmpty the jug, keep the steam wand open.");
        left = "Stop";
        right = "Continue";
    } else if (stage == Cleaning::AskAgain) {
        title = _descaleStopped ? "Stopped" : "Rinse done";
        std::snprintf(text, sizeof(text), "Close the steam wand.");
        left = "Done";
        right = _descaleStopped ? "Rinse" : "Rinse again";
    } else {
        // Its time: the soaks, and each portion at upstream's 300 ml in 40 s.
        float seconds = 0.0f;
        for (const descale_plan::Step &st : descale_plan::descaleSteps(tank))
            seconds += st.kind == descale_plan::Kind::Soak ? st.seconds : st.ml * 40.0f / descale_plan::kPortionMl;
        title = "Descale?";
        std::snprintf(text, sizeof(text), "Fill the tank with descaler.\nOpen the steam wand into a %.1f l jug.\n%d min.",
                      descale_plan::usableMl(tank) / 1000.0f, static_cast<int>(std::lround(seconds / 60.0f)));
        left = "Cancel";
        right = "Start";
    }
    wordAsk(title, text, left, right);
}

// As the controller refuses it. Not guardView(): that is about the drink, and names the warm-up first during the boost.
bool DrinksHome::backflushTooHot() const {
#ifdef GM_BREW_GUARD
    return brew_guard::tooHot(_controller->getCurrentTemp(), makeBackflushProfile(BACKFLUSH_PROFILE_ID).temperature);
#else
    return false;
#endif
}

void DrinksHome::askBackflush() {
    float seconds = 0.0f;
    for (const Phase &phase : makeBackflushProfile(BACKFLUSH_PROFILE_ID).phases)
        seconds += phase.duration;
    char text[64];
    std::snprintf(text, sizeof(text), "Put in the blind basket.\n%d s.", static_cast<int>(std::lround(seconds)));
    _askTooHot = backflushTooHot();
    wordAsk("Backflush?", _askTooHot ? "The boiler is too hot." : text, "Cancel", "Start");
    lv_obj_set_style_opa(_askGo, _askTooHot ? LV_OPA_40 : LV_OPA_COVER, 0);
}

void DrinksHome::wordAsk(const char *title, const char *text, const char *left, const char *right) {
    lv_obj_set_style_opa(_askGo, LV_OPA_COVER, 0);
    lv_label_set_text(_askTitle, title);
    lv_label_set_text(_askText, text);
    lv_label_set_text(_askLeft, left);
    lv_label_set_text(_askRight, right);
    lv_obj_update_layout(_ask);
    centreAt(_askTitle, kWidth / 2, 54 - kTop);
    centreAt(_askText, kWidth / 2, 108 - kTop);
    lv_obj_center(_askLeft);
    lv_obj_center(_askRight);
}

void DrinksHome::onAskButton(lv_event_t *e) {
    auto *self = static_cast<DrinksHome *>(lv_event_get_user_data(e));
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        if (lv_indev_get_act() != nullptr)
            lv_indev_get_point(lv_indev_get_act(), &self->_pressPoint);
        return;
    }
    const bool go = lv_obj_get_user_data(lv_event_get_current_target(e)) != nullptr;
    if (self->takeSwipe() || (go && restedTouch()))
        return;
    if (self->_sheetShown == Sheet::Backflush) {
        // Its water runs through the group, but it needs no warm one: only a boiler that is too hot holds it.
        if (go && self->backflushTooHot())
            return;
        if (go && !self->_controller->isActive()) {
            self->runBackflush();
            self->_sheetCloses = true; // with the change of screen, in loop(): hidden here, the drinks would show in between
        } else {
            self->showSheet(Sheet::None);
        }
        return;
    }
    if (self->asksAfterDescale()) {
        self->answerDescale(go);
        return;
    }
    if (!go || self->_controller->isActive()) {
        self->showSheet(Sheet::None);
        return;
    }
    if (self->runDescale(false))
        self->_sheetCloses = true; // as above
    else
        self->showSheet(Sheet::None);
}

// The questions after a descale and a rinse. Only "Done" ends it, once the steam wand is closed: the drink then comes
// back, and with it the heater.
void DrinksHome::answerDescale(bool go) {
    if (_controller->isActive())
        return;
    Cleaning next = Cleaning::None;
    if (_cleaning == Cleaning::AskRinse && !go) {
        _descaleStopped = true;
        next = Cleaning::AskAgain;
    } else if (_cleaning == Cleaning::AskAgain && go && _descaleStopped) {
        next = Cleaning::AskRinse; // the tank may still hold descaler
    } else if (go) {
        if (runDescale(true))
            _sheetCloses = true; // as for a descale's start
        return;                  // else the question stays
    }
    _cleaning = next;
    askDescale(next);
    if (next == Cleaning::None) {
        showSheet(Sheet::None);
        restoreAfterCleaning();
    }
}

// While it asks, the steam wand is open and hands are at it. The descale's profile stays selected, with no heat, and
// without steps, so that the brew switch does not run them again.
void DrinksHome::keepHeaterOff() {
    Profile &profile = _controller->getProfileManager()->getSelectedProfile();
    if (profile.id != DESCALING_PROFILE_ID)
        return; // another was selected elsewhere, as on the web
    if (profile.temperature != 0)
        profile.temperature = 0;
    if (!profile.phases.empty())
        profile.phases.clear();
}

// As upstream's cleaning schedule starts its descale: its utility profile, in brew mode, here with the steps from the
// tank's size. Only the profile in memory changes, as a drink's weight does: the stored one stays as it is.
bool DrinksHome::runDescale(bool rinse) {
    if (!_controller->getProfileManager()->selectProfile(DESCALING_PROFILE_ID))
        return false;
    const int tank = descale_plan::clampTank(_controller->getSettings().getTankMl());
    Profile &profile = _controller->getProfileManager()->getSelectedProfile();
    profile.phases.clear();
    for (const descale_plan::Step &st : rinse ? descale_plan::rinseSteps(tank) : descale_plan::descaleSteps(tank)) {
        char name[40];
        if (st.kind == descale_plan::Kind::Soak) {
            std::snprintf(name, sizeof(name), "%s %d of %d", rinse ? "Pause" : "Soak", st.number, st.of);
            profile.phases.push_back(systemPhase(name, PhaseType::PHASE_TYPE_PREINFUSION, 0, st.seconds, 0));
        } else {
            std::snprintf(name, sizeof(name), "%s %d of %d \xC2\xB7 %d ml", rinse ? "Rinse" : "Portion", st.number, st.of,
                          static_cast<int>(st.ml));
            profile.phases.push_back(systemPhase(name, PhaseType::PHASE_TYPE_BREW, 0, st.seconds, 100, st.ml));
        }
    }
    startCleaning(rinse ? Cleaning::Rinsing : Cleaning::Descaling);
    return true;
}

// As upstream's cleaning schedule starts its backflush. The schedule sees it start and resets "Backflush due".
void DrinksHome::runBackflush() {
    if (_controller->getProfileManager()->selectProfile(BACKFLUSH_PROFILE_ID))
        startCleaning(Cleaning::Backflushing);
}

// The cleaning profile is selected: runs it, and the drink comes back after it.
void DrinksHome::startCleaning(Cleaning stage) {
    if (_afterCleaning.empty())
        _afterCleaning = _selectedId;
    _cleaning = stage;
    _descaleStopped = false;
    _cleaningStartedMs = ::millis();
    _cleaningRan = false;
    _cleaningNearEnd = false;
    _controller->setMode(MODE_BREW);
    _controller->activate(); // as upstream's: a warning set to Error still asks first
}

bool DrinksHome::cleaningRuns() const {
    return _cleaning == Cleaning::Descaling || _cleaning == Cleaning::Rinsing || _cleaning == Cleaning::Backflushing;
}

// Once its process has ended: a descale asks what next, also when it was stopped; never started, or a backflush, it is
// over.
void DrinksHome::watchCleaning() {
    if (!cleaningRuns())
        return;
    // The controller drops a utility process as soon as it ends, so where it is comes from watching it run: in its last
    // step, and that step done but for the last half second (or its water pumped), it went through; else it was stopped.
    {
        std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
        Process *p = _controller->getProcess();
        if (p != nullptr && p->getType() == MODE_BREW && p->isActive()) {
            auto *bp = static_cast<BrewProcess *>(p);
            const char *id = _cleaning == Cleaning::Backflushing ? BACKFLUSH_PROFILE_ID : DESCALING_PROFILE_ID;
            if (bp->profile.id == id && static_cast<long>(bp->processStarted - _cleaningStartedMs) >= 0) {
                _cleaningRan = true;
                float targetMl = 0.0f;
                for (const Target &t : bp->currentPhase.targets) {
                    if (t.type == TargetType::TARGET_TYPE_PUMPED)
                        targetMl = t.value;
                }
                const unsigned long inPhase = ::millis() - bp->currentPhaseStarted;
                const bool last = bp->phaseIndex + 1 == bp->profile.phases.size();
                _cleaningNearEnd = last && (inPhase + 500 >= bp->getPhaseDuration() ||
                                            (targetMl > 0.0f && bp->waterPumped - bp->phaseStartedPumped >= targetMl - 15.0f));
                return;
            }
        }
    }
    // The start can take a moment, and a warning set to Error asks first.
    if (_controller->isActive() || _ui->isBrewConfirmVisible() || (!_cleaningRan && ::millis() - _cleaningStartedMs < 5000))
        return;
    const bool through = _cleaningRan && _cleaningNearEnd;
    const char *program = _cleaning == Cleaning::Backflushing ? "Backflush"
                          : _cleaning == Cleaning::Rinsing    ? "Rinse"
                                                              : "Descale";
    ESP_LOGI("DrinksHome", "%s ended %s", program, through ? "through its last step" : "before its end");
    const bool wandOpen = _cleaningRan || _cleaning == Cleaning::Rinsing;
    const Cleaning next = !wandOpen || _cleaning == Cleaning::Backflushing ? Cleaning::None
                          : through && _cleaning == Cleaning::Descaling    ? Cleaning::AskRinse
                                                                           : Cleaning::AskAgain;
    _descaleStopped = next != Cleaning::None && !through;
    _cleaning = next;
    askDescale(next);
}

void DrinksHome::restoreAfterCleaning() {
    // Not while a descale asks what next: the drink's heat would come out of the open steam wand (#672).
    if (_afterCleaning.empty() || cleaningRuns() || asksAfterDescale() || _controller->isActive() || _ui->isBrewConfirmVisible())
        return;
    // After a descale the profile in memory holds its steps: the drink's own comes back from flash.
    const std::string id = std::move(_afterCleaning);
    _afterCleaning.clear();
    _controller->selectDrink(id);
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
    watchHeldFlush();
    watchCleaning();
    if (asksAfterDescale() && !_controller->isActive())
        keepHeaterOff();    // again and again: a profile saved on the web reads the selected one back from flash
    restoreAfterCleaning(); // once the cleaning has ended, finished or stopped
    const bool show = shouldShow(current, target);
    if (show != _visible) {
        _visible = show;
        if (show) {
            lv_obj_clear_flag(_root, LV_OBJ_FLAG_HIDDEN);
            _touched = _touched && now - _lastTouchMs < 2000; // back from a screen the sheet opened: the drinks stay
            showSheet(Sheet::None);
            _lastUpdateMs = now - kUpdateMs;
        } else {
            lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (_sheetCloses && current == target)
        showSheet(Sheet::None);
    // The descale's next question, once the drinks are back.
    if (_visible && asksAfterDescale() && _sheetShown != Sheet::Descale)
        showSheet(Sheet::Descale);
    setHidden(_downArrow, !show || lv_obj_has_flag(_drinksView, LV_OBJ_FLAG_HIDDEN) ||
                              !lv_obj_has_flag(_sheet, LV_OBJ_FLAG_HIDDEN) || covered());
    // In the bar's middle, or right of its message when one shows (Petr, 2026-12-25).
    const int arrowX = (_groupHintWanted ? groupHintArrowX(_groupHint) : kWidth / 2) - lv_obj_get_width(_downArrow) / 2;
    if (lv_obj_get_x(_downArrow) != arrowX)
        lv_obj_set_x(_downArrow, arrowX);
    setHidden(_topEdge, !_visible || covered());
    setHidden(_groupHint, !_groupHintWanted || !_visible || covered());
    const bool screenChanged = current != _fontScreen;
    if (screenChanged || now - _lastUpdateMs >= kUpdateMs) {
        // The status bar's temperature, pressure and clock, all one size, above the drinks and the shot and on the menu, a
        // size up: the bar looks the same on all three, so it can stand still while the rest slides. Checked on a change
        // of screen, before its first frame, and on every update: the EEZ screens are built after init() and again on a
        // change of theme.
        _fontScreen = current;
        for (lv_obj_t *t : {objects.brew_dials__temp_text,
                            objects.brew_dials__temp_text_full,
                            objects.brew_dials__pressure_text,
                            objects.status_dials__temp_text,
                            objects.status_dials__temp_text_full,
                            objects.status_dials__pressure_text,
                            objects.new_menu_dials__temp_text,
                            objects.new_menu_dials__temp_text_full,
                            objects.new_menu_dials__pressure_text,
                            objects.steam_dials__temp_text,
                            objects.steam_dials__temp_text_full,
                            objects.steam_dials__pressure_text,
                            objects.water_dials__temp_text,
                            objects.water_dials__temp_text_full,
                            objects.water_dials__pressure_text,
                            objects.grind_dials__temp_text,
                            objects.grind_dials__temp_text_full,
                            objects.grind_dials__pressure_text,
                            objects.brew_dials__obj9,
                            objects.status_dials__obj9,
                            objects.new_menu_dials__obj9,
                            objects.steam_dials__obj9,
                            objects.water_dials__obj9,
                            objects.grind_dials__obj9}) {
            if (t != nullptr && lv_obj_get_style_text_font(t, LV_PART_MAIN) != &drinks_font_text_24)
                lv_obj_set_style_text_font(t, &drinks_font_text_24, 0);
        }
        const WifiSign wifi = _ui->isApActive()                                                ? WifiSign::Own
                              : !_controller->isWifiJoining() && WiFi.status() != WL_CONNECTED ? WifiSign::Off
                                                                                               : WifiSign::None;
        // The row that ends in the clock: its line is taller than the row, which must not scroll for it; and moved left,
        // so that a pressure of 10 bar and more keeps clear of the clock.
        for (lv_obj_t *clock : {objects.brew_dials__obj9, objects.status_dials__obj9, objects.new_menu_dials__obj9,
                                objects.steam_dials__obj9, objects.water_dials__obj9, objects.grind_dials__obj9}) {
            lv_obj_t *row = clock != nullptr ? lv_obj_get_parent(clock) : nullptr;
            if (row != nullptr && lv_obj_has_flag(row, LV_OBJ_FLAG_SCROLLABLE)) {
                lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
                lv_obj_set_pos(row, kBarIconsX, 1); // on the line of the temperature and the pressure
            }
            if (row != nullptr)
                showWifiSign(row, wifi);
        }
    }
    if (now - _lastUpdateMs >= kUpdateMs || _ui->barDegreesChanged()) {
        _lastUpdateMs = now;
        if (_sheetShown == Sheet::Backflush && backflushTooHot() != _askTooHot)
            askBackflush();
        _group = group_view::groupView(_controller);
        // Read before the target: a wake between the two must not pair standby's target of 0 with brew mode.
        const bool standby = _controller->getMode() == MODE_STANDBY;
        _warm.update(now, _controller->getCurrentTemp(), _controller->getTargetTemp(), _group.held, standby);
        if (_visible)
            update(now);
    }
}

void DrinksHome::setTint(lv_color_t top, lv_color_t bottom) { _tint.set(top, bottom); }

void DrinksHome::update(uint32_t now) {
    const float temp = _controller->getCurrentTemp();
    const float target = _controller->getTargetTemp();
    const guard_view::GuardView boiler = guard_view::guardView(_controller);
    // A boiler too hot to brew (#470) shows its number as the warm-up does, until a touch brings the drinks up.
    const bool warm = _warm.warm() && !boiler.tooHot;
    const bool number = warm_up::showNumber(warm, now, _lastTouchMs, _touched);
    if (number != _showingNumber) {
        _showingNumber = number;
        changed();
        if (number)
            showSheet(Sheet::None);
    }
    setHidden(_numberView, !number);
    setHidden(_tint.obj(), !number); // a multiply layer over the drinks would slow every frame of their scrolling
    setHidden(_drinksView, number);
    _groupHintWanted =
        setGroupHint(_groupHint, boiler, _group, objects.obj0__steam_switch_on, objects.brew_dials__obj9) && !number;

    const float fraction = warm ? 1.0f : warm_up::colourFraction(temp, target);
    if (warm) {
        setTint(kCream, kCream);
    } else {
        // In steps: each change of the tint redraws the whole screen through the multiply layer. The amber deepens to
        // red-orange only for a boiler too hot to brew: above the target in a boost, and while it settles back, it
        // stays amber (Petr, 2026-12-25), so that ready is a small step from amber to cream.
        const float hot = boiler.tooHot ? warm_up::hotFraction(temp, target) : 0.0f;
        const lv_color_t c = hot > 0.0f ? mix(kHot, kHottest, std::round(hot * kTintSteps) / kTintSteps)
                                        : mix(kCold, kHot, std::round(fraction * kTintSteps) / kTintSteps);
        setTint(mix(c, lv_color_white(), 0.22f), mix(c, lv_color_black(), 0.30f));
    }
    // Ready: the drinks fade in over the number.
    if (warm && !_wasWarm && _showingNumberBefore)
        lv_obj_fade_in(_drinksView, kFadeMs, 0);
    _wasWarm = warm;
    _showingNumberBefore = number;

    if (number) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", _ui->barDegrees());
        setText(_number, buf);
        const lv_coord_t barW = static_cast<lv_coord_t>(kBarW * _warm.progress());
        if (lv_obj_get_width(_bar) != barW)
            lv_obj_set_width(_bar, barW);
        std::snprintf(buf, sizeof(buf), "%d\xC2\xB0", wholeDegrees(target));
        bool moved = setText(_numberTarget, buf);
        // The time left, only where something backs it: the boost's own count of the heat it still owes; nothing
        // while it cools back down (no model of that yet); otherwise the rise of the last half minute.
        const char *pill = boiler.tooHot ? "TOO HOT" : _group.boosting ? "BOOST" : _group.held ? "COOLING" : nullptr;
        if (boiler.tooHot) {
            // How long until shots start again, from how fast it falls.
            if (boiler.secondsToLimit > 0)
                std::snprintf(buf, sizeof(buf), "~%u min", static_cast<unsigned>((boiler.secondsToLimit + 59) / 60));
            else
                buf[0] = '\0';
        } else if (_group.boosting || _group.held || _group.group == group_view::GroupView::Group::Warming) {
            // The warm-up's one countdown to ready, as the status bar shows it; none during the boost itself.
            const uint32_t m = group_view::readyMinutes(_group);
            if (m > 0)
                std::snprintf(buf, sizeof(buf), "~%u min", static_cast<unsigned>(m));
            else
                buf[0] = '\0';
        } else if (_warm.secondsToTarget() > 0) {
            const uint32_t m = (_warm.secondsToTarget() + 59) / 60;
            std::snprintf(buf, sizeof(buf), "~%u min", static_cast<unsigned>(m));
        } else {
            buf[0] = '\0';
        }
        moved = setText(_numberLeft, buf) || moved;
        setHidden(_numberPill, pill == nullptr);
        if (pill != nullptr && setText(_numberPillText, pill)) {
            lv_obj_update_layout(_numberPill);
            centreAt(_numberPill, kWidth / 2, kPillY);
        }
        if (moved) {
            lv_obj_update_layout(_numberView);
            lv_obj_set_pos(_numberTarget, kBarX + kBarW + 12, kBarY - lv_obj_get_height(_numberTarget) / 2);
            lv_obj_set_pos(_numberLeft, kBarX - 12 - lv_obj_get_width(_numberLeft), kBarY - lv_obj_get_height(_numberLeft) / 2);
        }
        prepareSheetRow();
        return;
    }
    // The drinks take one flat colour: cream once warm, else the temperature's, in steps so that it changes rarely.
    const int inkStep = warm ? -1 : static_cast<int>(fraction * kInkSteps + 0.5f);
    if (inkStep != _inkStep) {
        _inkStep = inkStep;
        _ink = warm ? kCream : mix(mix(kCold, kHot, static_cast<float>(inkStep) / kInkSteps), lv_color_white(), 0.12f);
        if (!_cells.empty())
            applyInk(); // in place: a rebuild would drop a touch on the row
    }
    rebuildDrinks();
    placeSheetActions(); // a grinder set up or taken away since
    if (fading())
        return; // a picture taken now would be as dark as the drinks still are
    // Ahead of the next swipe, so that it starts at once; not under a finger, which it would keep waiting.
    if (prepareSheetRow())
        return; // one picture a pass: each takes a few frames' time
    if (_row.pictureHeld() && lv_disp_get_inactive_time(nullptr) > kSwipesOverMs)
        _row.showPicture(false);
    else if (_row.pictureStale() && lv_disp_get_inactive_time(nullptr) > (covered() ? kSwipesOverMs : 300))
        _row.takePicture(); // later under the brew screen: the swipe back to the drinks often comes at once
    else if (_pullStale && _sheetShown == Sheet::None && lv_disp_get_inactive_time(nullptr) > kSwipesOverMs)
        takePull();
    else if (_idleDrink && !_showingNumber && _sheetShown == Sheet::None && lv_disp_get_inactive_time(nullptr) > 300) {
        const int i = drinks::indexOf(_drinks, _selectedId);
        if (i >= 0)
            _idleDrink(_drinks[i]);
    }
}

bool DrinksHome::prepareSheetRow() {
    const uint32_t idle = lv_disp_get_inactive_time(nullptr);
    if (_sheetRow.pictureHeld() && idle > kSwipesOverMs)
        _sheetRow.showPicture(false);
    else if (_sheetRow.pictureStale() && idle > (covered() ? kSwipesOverMs : 300))
        return _sheetRow.takePicture();
    return false;
}

void DrinksHome::changed() {
    _pullStale = true;
    if (++_version == 0)
        _version = 1;
}

drinks_ui::DrinksPicture DrinksHome::pictureOfDrinks(uint32_t bytes) const {
    if (_sheetShown != Sheet::None || _showingNumber || fading())
        return {};
    return {!_pullStale && _pullBytes >= bytes ? _underBuf : nullptr, _version};
}

void DrinksHome::rebuildDrinks() {
    DrinkStore *store = _controller->getDrinkStore();
    std::vector<drinks::Drink> list = store->list();
    drinks::Drink sel;
    _selectedId = store->selected(sel) ? sel.id : std::string();
    std::string key;
    for (const auto &d : list)
        key += "|" + d.id + "," + d.name + "," + drinks::iconName(d.icon) + "," + std::to_string(d.weightG) + "," + d.profileId +
               "," + drinks::afterName(d.after);
    const bool listChanged = key != _shownKey;
    if (_profilesChanged.exchange(false) || listChanged) {
        // What the row shows of each drink's profile, read from flash only when the drinks or the profiles change.
        _shownKey = key;
        _drinks = list;
        _looks.clear();
        for (const auto &d : _drinks) {
            Profile profile;
            const bool hasProfile = _controller->getProfileManager()->loadProfile(String(d.profileId.c_str()), profile);
            const float profileWeight = hasProfile && profile.isVolumetric() ? profile.getTotalVolume() : 0.0f;
            _looks.push_back({drinkIconImage(drinks::iconFor(d, profileWeight))});
        }
        _rowBuilt = false;
    }
    if (_rowBuilt) {
        applySelection(); // the cheap part: nothing is built or read
        return;
    }
    _rowBuilt = true;

    _row.showPicture(false);
    lv_obj_clean(_row.content());
    _row.setColumns(static_cast<int>(_drinks.size()));
    changed();
    _cells.clear();
    for (size_t i = 0; i < _drinks.size(); i++) {
        const drinks::Drink &d = _drinks[i];
        const Look &look = _looks[i];
        void *index = reinterpret_cast<void *>(static_cast<intptr_t>(i));
        // A column of its own, so that the row snaps to columns.
        lv_obj_t *cell = plain(_row.content());
        lv_obj_set_size(cell, kColumnW, kStripH);
        lv_obj_set_pos(cell, static_cast<lv_coord_t>(i) * kColumnW, 0);
        const int x = kColumnW / 2;
        auto badgeAt = [&](int d, int bx, int by) { // a badge overlaps the button's edge, so a tap on it is a tap on the drink
            lv_obj_t *badge = circle(cell, d, bx, by);
            lv_obj_set_user_data(badge, index);
            lv_obj_add_event_cb(badge, onDrinkEvent, LV_EVENT_ALL, this);
            return badge;
        };

        Cell c{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, -1};
        c.button = circle(cell, kDrinkD, x, kDrinkY);
        lv_obj_set_style_border_width(c.button, 3, 0);
        lv_obj_set_style_border_color(c.button, _ink, 0);
        lv_obj_set_style_bg_color(c.button, _ink, 0);
        lv_obj_add_flag(c.button, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(c.button, index);
        lv_obj_add_event_cb(c.button, onDrinkEvent, LV_EVENT_ALL, this);
        c.icon = lv_img_create(c.button);
        lv_img_set_src(c.icon, look.icon);
        lv_obj_set_style_img_recolor_opa(c.icon, LV_OPA_COVER, 0);
        lv_obj_add_flag(c.icon, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_center(c.icon);

        if (d.after == drinks::AfterShot::Steam) { // steam afterwards: a puff at the top right
            lv_obj_t *badge = badgeAt(44, x + 44, kDrinkY - 42);
            c.steam = badge;
            lv_obj_set_style_bg_color(badge, _ink, 0);
            lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(badge, 2, 0);
            lv_obj_set_style_border_color(badge, lv_color_black(), 0);
            lv_obj_t *puff = lv_img_create(badge);
            lv_img_set_src(puff, &drinks_icon_puff);
            lv_obj_set_style_img_recolor(puff, lv_color_black(), 0);
            lv_obj_set_style_img_recolor_opa(puff, LV_OPA_COVER, 0);
            lv_obj_add_flag(puff, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
            lv_obj_center(puff);
        }
        // On the selected drink: the one the brew switch brews.
        c.play = badgeAt(32, x + 43, kDrinkY + 41);
        lv_obj_set_style_bg_color(c.play, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(c.play, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c.play, 2, 0);
        lv_obj_set_style_border_color(c.play, _ink, 0);
        c.playMark = label(c.play, &lv_font_montserrat_14, _ink);
        lv_label_set_text(c.playMark, LV_SYMBOL_PLAY);
        lv_obj_align(c.playMark, LV_ALIGN_CENTER, 1, 0);

        // Only the name, which the web UI sets: on up to three lines (Petr, 2026-12-24), and cut short past that.
        lv_obj_t *name = label(cell, &drinks_font_text_21, _ink);
        lv_obj_set_width(name, kColumnW - 2); // "Cappuccino" on one line
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(name, LV_LABEL_LONG_WRAP);
        lv_label_set_text(name, d.name.c_str());
        lv_obj_update_layout(name);
        const lv_coord_t threeLines = 3 * lv_font_get_line_height(&drinks_font_text_21);
        if (lv_obj_get_height(name) > threeLines) {
            lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
            lv_obj_set_height(name, threeLines);
            lv_obj_update_layout(name);
        }
        lv_obj_set_pos(name, x - lv_obj_get_width(name) / 2, kCaptionTop);
        c.name = name;
        _cells.push_back(c);
    }
    _row.layOut();
    if (listChanged)
        _row.toStart(); // a row scrolled aside would hide the drink that a save put first
    applySelection();
}

void DrinksHome::applySelection() {
    for (size_t i = 0; i < _cells.size() && i < _drinks.size(); i++) {
        const bool selected = _drinks[i].id == _selectedId;
        Cell &c = _cells[i];
        if (c.selected == (selected ? 1 : 0))
            continue; // a style set redraws, even to the same value
        c.selected = selected ? 1 : 0;
        _row.changed();
        changed();
        lv_obj_set_style_bg_opa(c.button, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_img_recolor(c.icon, selected ? lv_color_black() : _ink, 0);
        if (selected)
            lv_obj_clear_flag(c.play, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_add_flag(c.play, LV_OBJ_FLAG_HIDDEN);
    }
}

void DrinksHome::applyInk() {
    _row.changed();
    changed();
    for (Cell &c : _cells) {
        lv_obj_set_style_border_color(c.button, _ink, 0);
        lv_obj_set_style_bg_color(c.button, _ink, 0);
        if (c.steam != nullptr)
            lv_obj_set_style_bg_color(c.steam, _ink, 0);
        lv_obj_set_style_border_color(c.play, _ink, 0);
        lv_obj_set_style_text_color(c.playMark, _ink, 0);
        lv_obj_set_style_text_color(c.name, _ink, 0);
        c.selected = -1; // the icon's colour depends on the selection
    }
    applySelection();
}

void DrinksHome::updateDots() {
    // One dot per button of the sheet once they don't all fit; the ones in view are bright.
    const int n = static_cast<int>(_sheetColumns.size());
    const int first = _sheetRow.first();
    if (first == _dotsFirst && n == _dotsCount)
        return;
    if (n != _dotsCount) {
        lv_obj_clean(_dots);
        for (int i = 0; n > kSheetInView && i < n; i++) {
            lv_obj_t *dot = circle(_dots, 7, kWidth / 2 + (i * 2 - (n - 1)) * 7, 4);
            lv_obj_set_style_bg_color(dot, kCream, 0);
        }
    }
    _dotsFirst = first;
    _dotsCount = n;
    for (int i = 0; n > kSheetInView && i < n; i++)
        lv_obj_set_style_bg_opa(lv_obj_get_child(_dots, i), i >= first && i < first + kSheetInView ? LV_OPA_COVER : 90, 0);
}

bool DrinksHome::fading() const { return lv_obj_get_style_opa(_drinksView, 0) != LV_OPA_COVER; }

void DrinksHome::endFade() {
    if (!fading())
        return;
    lv_anim_del(_drinksView, nullptr);
    lv_obj_remove_local_style_prop(_drinksView, LV_STYLE_OPA, 0);
}

bool DrinksHome::takePull() {
#ifdef GM_DRIVER_PULLS_SHEET
    // Both pictures the driver pulls the sheet with, taken while nothing moves where it can be: the first movement
    // need not wait for them, and no touch is lost while they draw.
    Driver *driver = _ui->getPanelDriver();
    if (driver == nullptr || !driver->canPullSheet())
        return false;
    const uint32_t bytes = lv_snapshot_buf_size_needed(_root, LV_IMG_CF_TRUE_COLOR);
    if (_pullBytes < bytes) {
        lv_mem_free(_underBuf);
        lv_mem_free(_sheetBuf);
        _underBuf = lv_mem_alloc(bytes); // in PSRAM on the device
        _sheetBuf = lv_mem_alloc(bytes);
        _pullBytes = _underBuf != nullptr && _sheetBuf != nullptr ? bytes : 0;
    }
    // A snapshot draws its object even when hidden, but not a hidden child: the drinks are taken with the sheet
    // hidden, and the sheet as it is. Hiding an open sheet for the moment redraws it once; a closed one is left alone.
    endFade(); // a finger did not wait for it
    const bool open = _sheetShown != Sheet::None;
    lv_img_dsc_t dsc;
    if (open)
        lv_obj_add_flag(_sheet, LV_OBJ_FLAG_HIDDEN);
    const bool under = _pullBytes > 0 &&
                       lv_snapshot_take_to_buf(_root, LV_IMG_CF_TRUE_COLOR, &dsc, _underBuf, _pullBytes) == LV_RES_OK &&
                       dsc.header.w == kWidth;
    if (open)
        lv_obj_clear_flag(_sheet, LV_OBJ_FLAG_HIDDEN);
    // The sheet's picture is of its row's start, where it always opens; until it is back there, the pictures stay stale.
    if (!_sheetRow.atStart())
        return under;
    const bool sheet = under && lv_snapshot_take_to_buf(_sheet, LV_IMG_CF_TRUE_COLOR, &dsc, _sheetBuf, _pullBytes) == LV_RES_OK &&
                       dsc.header.w == kWidth; // the stride both pictures share
    _pullStale = !sheet;
    return sheet;
#else
    return false;
#endif
}

bool DrinksHome::pullSheetByDriver(bool opening) {
#ifdef GM_DRIVER_PULLS_SHEET
    // The sheet follows the finger down over the drinks, and back up, the way a phone's shade does. The driver sends
    // both pictures straight to the panel; LVGL takes the state the panel shows once the finger lifts.
    Driver *driver = _ui->getPanelDriver();
    lv_indev_t *indev = lv_indev_get_act();
    if (indev == nullptr || driver == nullptr || !driver->canPullSheet())
        return false;
    if (opening)
        _sheetRow.toStart(); // a finger may have moved it since it was hidden
    if (_pullStale && !takePull())
        return false;
    SheetPull pull;
    // Scrolled along its row, the sheet goes up as it shows now.
    pull.sheet = _sheetRow.atStart() ? static_cast<const uint16_t *>(_sheetBuf) : nullptr;
    pull.under = static_cast<const uint16_t *>(_underBuf);
    pull.stride = static_cast<int16_t>(kWidth);
    pull.area = {0, static_cast<int16_t>(kTop), static_cast<int16_t>(kWidth), static_cast<int16_t>(kHeight)};
    pull.opening = opening;
    const bool open = driver->pullSheet(pull); // returns once the finger has lifted and the sheet has settled
    lv_indev_wait_release(indev);
    lv_indev_reset(indev, nullptr);
    lv_disp_trig_activity(nullptr); // LVGL saw no touch meanwhile: no picture is taken before the next swipe has had its chance
    withoutRedraw([&] { showSheet(open ? Sheet::Status : Sheet::None); });
    return true;
#else
    (void)opening;
    return false;
#endif
}

void DrinksHome::showSheet(Sheet sheet) {
    // The sheet always opens on its first buttons; one that a swipe up did not close keeps its place.
    if (sheet != Sheet::Status || _sheetShown != Sheet::Status)
        _sheetRow.toStart();
    _sheetShown = sheet;
    _sheetCloses = false;
    for (auto [obj, shown] : {std::pair<lv_obj_t *, bool>{_sheet, sheet == Sheet::Status},
                              {_ask, sheet == Sheet::Descale || sheet == Sheet::Backflush}}) {
        if (shown) {
            lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(obj);
        } else {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        }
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
    // One tap selects the drink and opens its brew screen (Petr, 2026-12-24): "selected" is no step of its own.
    const bool selected = d.id == _selectedId;
    const std::string previous = _selectedId;
    if (!selected) {
        _row.showPicture(false); // the picture does not show the choice
        // Shown before the profile is read and the choice written to flash, which takes a moment on the module.
        _selectedId = d.id;
        applySelection();
        lv_refr_now(nullptr);
    }
    // Applied on every tap: the profile may have been changed elsewhere since, or the drink never applied after a start.
    if (!_controller->selectDrink(d.id)) {
        _selectedId = previous; // its profile is gone: brewing now would brew another
        applySelection();
        return;
    }
    _controller->updateLastAction(); // a drink chosen is use: the standby time starts again. A bare touch, which
                                     // water or a cloth can make too, is not
    if (_openDrink)
        _openDrink(d);
}

void DrinksHome::onGesture(lv_dir_t dir) {
    touch();
    if (_sheetShown == Sheet::Descale || _sheetShown == Sheet::Backflush) {
        if (asksAfterDescale())
            return;             // answered with its buttons only: the heater comes on after "Done"
        showSheet(Sheet::None); // any swipe: the same as the left button
        return;
    }
    if (_sheetShown != Sheet::None) {
        if (dir == LV_DIR_TOP && !pullSheetByDriver(false))
            showSheet(Sheet::None);
        return;
    }
    // Up leads nowhere: the drinks UI has no menu; what it held is on the sheet (#423).
    if (dir == LV_DIR_BOTTOM) {
        if (!pullSheetByDriver(true))
            showSheet(Sheet::Status);
    }
    // Sideways, the row scrolls itself.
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
    self->sheetTouch(action, lv_event_get_code(e));
}

void DrinksHome::onSheetPicture(int column, int x, lv_event_code_t code) {
    if (code == LV_EVENT_PRESSED) {
        // Only on a button, as when the buttons show.
        _sheetPressed = -1;
        lv_point_t at;
        lv_indev_get_point(lv_indev_get_act(), &at);
        if (column >= 0 && column < static_cast<int>(_sheetColumns.size()) &&
            std::hypot(x - kSheetColumnW / 2, at.y - kTop - kSheetButtonY) <= kSheetButtonD / 2 + kSheetTouchPx)
            _sheetPressed = _sheetColumns[static_cast<size_t>(column)];
    }
    if (_sheetPressed >= 0)
        sheetTouch(_sheetPressed, code);
}

void DrinksHome::sheetTouch(int action, lv_event_code_t code) {
    if (code == LV_EVENT_PRESSED) {
        if (lv_indev_get_act() != nullptr)
            lv_indev_get_point(lv_indev_get_act(), &_pressPoint);
        // Read once per touch: a save from the web between press and click must not move the flush to the other.
        _flushHeld = _controller->getSettings().getFlushDuration() == 0;
        _flushPressMs = lv_tick_get();
        _flushOriginSet = false;
        _flushMoved = false;
        return;
    }
    if (code == LV_EVENT_PRESSING) {
        if (action != 1 || !_flushHeld || _flushMoved || !stillHeld())
            return;
    }
    if (code == LV_EVENT_CLICKED && takeSwipe())
        return;
    if (action != 1 && code != LV_EVENT_CLICKED)
        return;
    if (action == 1) {
        // Held: the pump runs while the finger is down, so it starts once the press has stayed put a moment. Timed: on
        // the click. Either way a swipe that starts on Flush (to close the sheet) starts nothing.
        if (code != (_flushHeld ? LV_EVENT_PRESSING : LV_EVENT_CLICKED))
            return;
        _flushMoved = true; // started: once per touch
    }
    // Standby, Info and the way to a cleaning program's question start nothing, and a held flush is meant to last.
    if (code == LV_EVENT_CLICKED && action != 0 && action != kActionDescale && action != kActionBackflush &&
        action != kActionWifi && restedTouch())
        return;
    if (action == kActionDescale) {
        askDescale(Cleaning::None); // the tank's size may have changed on the web
        showSheet(Sheet::Descale);
        return;
    }
    if (action == kActionBackflush) {
        askBackflush();
        showSheet(Sheet::Backflush);
        return;
    }
    _sheetCloses = true; // with the change of screen, in loop(): hidden here, the drinks would show in between
    switch (action) {
    case 0:
        _controller->activateStandby();
        break;
    case 1:
        _controller->onFlush();
        // As upstream's flush button: always, since the release ends only a held flush, whichever onFlush() started.
        _ui->onTouchFlushStart();
        if (_flushHeld) {
            if (!_flushOriginSet)
                _flushOrigin = _pressPoint;
            _flushWatched = true;
        }
        break;
    case 2:
        _controller->setMode(MODE_STEAM);
        break;
    case 3:
        _controller->setMode(MODE_WATER);
        break;
    case kActionGrind:
        _controller->setMode(MODE_GRIND);
        break;
    case kActionWifi:
        // Info: the web UI's address and QR code. Its Back leads to upstream's menu, which the drinks UI turns into the
        // drinks (#423).
        _ui->changeScreen(SCREEN_ID_INFO_SCREEN);
        break;
    default:
        break;
    }
}

bool DrinksHome::stillHeld() {
    // The first point may be the last touch's: the movement counts from the first point that differs from it.
    lv_indev_t *indev = lv_indev_get_act();
    if (indev == nullptr)
        return false;
    lv_point_t at;
    lv_indev_get_point(indev, &at);
    if (!_flushOriginSet) {
        if (at.x != _pressPoint.x || at.y != _pressPoint.y) {
            _flushOrigin = at;
            _flushOriginSet = true;
        }
    } else if (std::abs(at.x - _flushOrigin.x) > kFlushStillPx || std::abs(at.y - _flushOrigin.y) > kFlushStillPx) {
        _flushMoved = true;
        return false;
    }
    return lv_tick_elaps(_flushPressMs) >= kFlushHoldMs;
}

void DrinksHome::watchHeldFlush() {
    if (!_flushWatched)
        return;
    lv_indev_t *indev = lv_indev_get_next(nullptr);
    while (indev != nullptr && lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER)
        indev = lv_indev_get_next(indev);
    if (indev == nullptr || !_controller->isActive() || indev->proc.state != LV_INDEV_STATE_PRESSED) {
        _flushWatched = false; // ended, or released: DefaultUI stops it on the release
        return;
    }
    lv_point_t at;
    lv_indev_get_point(indev, &at);
    if (std::abs(at.x - _flushOrigin.x) > kFlushSlopPx || std::abs(at.y - _flushOrigin.y) > kFlushSlopPx) {
        _flushWatched = false;
        _controller->onFlushRelease();
    }
}

void DrinksHome::onTopEdge(lv_event_t *e) {
    auto *self = static_cast<DrinksHome *>(lv_event_get_user_data(e));
    lv_indev_t *indev = lv_indev_get_act();
    if (indev == nullptr)
        return;
    lv_indev_wait_release(indev);
    self->onGesture(lv_indev_get_gesture_dir(indev));
}

bool DrinksHome::covered() const { return _coveredBy && _coveredBy(); }

#endif // GM_DRINKS
