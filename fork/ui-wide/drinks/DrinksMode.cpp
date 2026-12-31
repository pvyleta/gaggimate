// Built only with the drinks UI: the wide envs without it compile this folder too.
#if defined(GM_DRINKS)

#include <WideUiFirst.h> // the wide layout's screens and objects, ahead of upstream's same-guarded headers

#include "DrinksMode.h"

#include "DrinksAssets.h"
#include "DrinksRest.h"
#include "DrinksWidgets.h"
#include <WarmUp.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <display/core/Controller.h>
#include <display/core/constants.h>
#include <display/core/process/GrindProcess.h>
#include <display/core/process/PumpProcess.h>
#include <display/ui/default/DefaultUI.h>

namespace {

using namespace drinks_ui;

constexpr uint32_t kUpdateMs = 250;
constexpr int kNameY = 162 - kTop;   // under the icon, as the brew screen's drink name
constexpr int kNumberY = 96 - kTop;  // the big number's middle
constexpr int kTargetY = 182 - kTop; // the target, between minus and plus
constexpr int kSetterD = 48;
constexpr int kSetterDx = 128; // minus and plus, either side of the middle
constexpr int kHintY = 231 - kTop;
constexpr int kPillY = 174 - kTop;   // the activity's pill, under the action's ring
constexpr float kSteamReadyC = 5.0f; // as upstream counts steam ready: within this of its target

const lv_color_t kCream = cream();
const lv_color_t kMuted = creamMuted();
const lv_color_t kCold = lv_color_hex(0x6E9BFF); // the drinks' warm-up blend, cold to warm
const lv_color_t kHot = lv_color_hex(0xFFB054);
const lv_color_t kStopRed = lv_color_hex(0xC0392B);

lv_obj_t *setter(lv_obj_t *parent, int x, const char *symbol) {
    lv_obj_t *b = circle(parent, kSetterD, x, kTargetY);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, kCream, 0);
    lv_obj_set_style_bg_color(b, kCream, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_ext_click_area(b, 12);
    lv_obj_t *s = label(b, &lv_font_montserrat_24, kCream);
    lv_label_set_text(s, symbol);
    lv_obj_center(s);
    return b;
}

} // namespace

DrinksMode::DrinksMode(Controller *controller, DefaultUI *ui) : _controller(controller), _ui(ui) {}

void DrinksMode::init() { build(); }

void DrinksMode::build() {
    _root = plain(lv_layer_top());
    lv_obj_set_size(_root, kWidth, kHeight);
    lv_obj_set_pos(_root, 0, kTop);
    lv_obj_set_style_bg_color(_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(_root, onGesture, LV_EVENT_GESTURE, this);

    // First column: what the mode is.
    _icon = lv_img_create(_root);
    lv_obj_add_flag(_icon, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_style_img_recolor(_icon, kCream, 0);
    lv_obj_set_style_img_recolor_opa(_icon, LV_OPA_COVER, 0);
    _symbol = label(_root, &lv_font_montserrat_34, kCream);
    lv_label_set_text(_symbol, LV_SYMBOL_TINT);
    lv_obj_update_layout(_symbol);
    centreAt(_symbol, kColumnX[0], kButtonY);
    _name = label(_root, &drinks_font_text_21, kCream);

    // The middle: the number big, white under a tint that gives it the colour; the target under it.
    _number = label(_root, &drinks_font_number_96, lv_color_white());
    lv_obj_set_style_text_letter_space(_number, -3, 0);
    _unit = label(_root, &drinks_font_text_24, kCream);
    _tint.create(_root);
    _target = label(_root, &drinks_font_text_24, kMuted);
    _minus = setter(_root, kWidth / 2 - kSetterDx, LV_SYMBOL_MINUS);
    _plus = setter(_root, kWidth / 2 + kSetterDx, LV_SYMBOL_PLUS);
    lv_obj_add_event_cb(_minus, onMinus, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(_plus, onPlus, LV_EVENT_CLICKED, this);

    // Last column: Ready for steam; Start and Stop for water and the grind, as the brew screen's.
    _action = circle(_root, kButtonD, kColumnX[3], kButtonY);
    lv_obj_set_style_border_width(_action, 2, 0);
    lv_obj_set_style_border_color(_action, kCream, 0);
    lv_obj_set_style_bg_color(_action, kCream, 0);
    lv_obj_set_style_bg_color(_action, lv_color_hex(0xA89F94), LV_STATE_PRESSED);
    lv_obj_clear_flag(_action, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_ext_click_area(_action, 16);
    lv_obj_add_event_cb(_action, onAction, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(_action, onAction, LV_EVENT_CLICKED, this);
    _actionGlyph = label(_action, &lv_font_montserrat_34, lv_color_black());
    _actionPuff = lv_img_create(_action); // steam's: the puff, cream while it heats, black on cream once ready
    lv_img_set_src(_actionPuff, &drinks_icon_puff_button);
    lv_obj_set_style_img_recolor_opa(_actionPuff, LV_OPA_COVER, 0);
    lv_obj_center(_actionPuff);
    lv_obj_add_flag(_actionPuff, LV_OBJ_FLAG_HIDDEN);
    _actionLabel = label(_root, &drinks_font_text_20, kCream);
    _badge.build(_root, kButtonD, kColumnX[3], kButtonY, kPillY, &drinks_font_text_16);

    lv_obj_t *up = label(_root, &lv_font_montserrat_14, creamHint());
    lv_label_set_text(up, LV_SYMBOL_UP);
    lv_obj_update_layout(up);
    centreAt(up, kWidth / 2, kHintY);
    lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
}

void DrinksMode::loop() {
    if (_root == nullptr)
        return;
    const int mode = _controller->getMode();
    const bool ours = (mode == MODE_STEAM || mode == MODE_WATER || mode == MODE_GRIND) && !_controller->isErrorState() &&
                      _controller->getDrinkStore() != nullptr;
    // A steam drink's shot summary stays on top until it leaves; the steam screen follows it.
    if (!ours || (_coveredBy && _coveredBy())) {
        if (_shownMode >= 0) {
            _shownMode = -1;
            lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }
    // Shown at once on the change of mode: upstream's screen follows a pass later, and must not show for it.
    if (mode != _shownMode)
        show(mode);
    const uint32_t now = lv_tick_get();
    if (now - _lastUpdateMs < kUpdateMs && !_ui->barDegreesChanged())
        return;
    _lastUpdateMs = now;
    update();
}

void DrinksMode::show(int mode) {
    _shownMode = mode;
    _actionState = -1;
    _pouredMl = 0.0f;
    const bool water = mode == MODE_WATER;
    setHidden(_icon, water);
    setHidden(_symbol, !water);
    if (!water) {
        // The puff at a button's size: LVGL 8 cannot zoom an alpha-only image.
        lv_img_set_src(_icon, mode == MODE_STEAM ? &drinks_icon_puff_button : &drinks_icon_bean);
        lv_obj_update_layout(_icon);
        centreAt(_icon, kColumnX[0], kButtonY);
    }
    lv_label_set_text(_name, mode == MODE_STEAM ? "Steam" : water ? "Water" : "Grind");
    lv_obj_update_layout(_name);
    centreAt(_name, kColumnX[0], kNameY);
    lv_label_set_text(_number, "");
    // The steam temperature is set once, in the web UI; the grind's target and water's temperature stay here.
    // No setters here (Petr, 2026-12-24): the drinks UI stays simple, and each target is a preset set on the web.
    setHidden(_minus, true);
    setHidden(_plus, true);
    _badge.hide();
    setHidden(_actionLabel, false);
    // The grind screen's mode switch reaches 2 px above the status bar's bottom edge, out from under this cover. Its
    // hidden flag belongs to the EEZ flow, so it is made see-through instead; the drinks UI never shows that screen.
    if (objects.mode_switch1 != nullptr)
        lv_obj_set_style_opa(objects.mode_switch1, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(_root);
    _lastUpdateMs = lv_tick_get() - kUpdateMs;
    update();
}

bool DrinksMode::grindByWeight() const {
    return _controller->getSettings().isVolumetricTarget() &&
           _controller->getGrindScaleSource() != VolumetricMeasurementSource::INACTIVE;
}

void DrinksMode::update() {
    char buf[32];
    if (_shownMode == MODE_GRIND) {
        bool grinding = false;
        float value = 0.0f;
        {
            std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
            Process *p = _controller->getProcess();
            if (p != nullptr && p->getType() == MODE_GRIND && p->isActive()) {
                auto *gp = static_cast<GrindProcess *>(p);
                grinding = true;
                value = gp->target == ProcessTarget::VOLUMETRIC ? static_cast<float>(gp->currentVolume)
                                                                : (::millis() - gp->started) / 1000.0f;
            }
        }
        const bool byWeight = grindByWeight();
        const float target = byWeight ? static_cast<float>(_controller->getSettings().getTargetGrindVolume())
                                      : _controller->getTargetGrindDuration() / 1000.0f;
        // Idle, the number is the target; grinding, how far it has come.
        std::snprintf(buf, sizeof(buf), "%.1f", std::max(grinding ? value : target, 0.0f));
        setNumber(buf, false);
        setText(_unit, byWeight ? "g" : "s");
        std::snprintf(buf, sizeof(buf), grinding ? "of %.*f %s" : "Target %.*f %s", byWeight ? 1 : 0, target,
                      byWeight ? "g" : "s");
        setTarget(buf);
        setAction(grinding);
        if (grinding)
            showBadge("Grinding", activity::grinding(), target > 0.0f ? value / target : -1.0f);
        else
            showBadge(nullptr, kCream, 0.0f);
    } else {
        const float temp = _controller->getCurrentTemp();
        const float target = _controller->getTargetTemp();
        const bool pouring = _shownMode == MODE_WATER && updatePour();
        // While water pours, the number is what has come out; the status bar keeps the temperature.
        std::snprintf(buf, sizeof(buf), "%d", pouring ? static_cast<int>(std::lround(_pouredMl)) : _ui->barDegrees());
        setNumber(buf, !pouring);
        setText(_unit, pouring ? "ml"
                               : "\xC2\xB0"
                                 "C");
        const int targetDegrees = static_cast<int>(std::lround(target));
        const int pouredMl = static_cast<int>(std::lround(_pouredMl));
        if (!pouring && pouredMl > 0)
            std::snprintf(buf, sizeof(buf), "%d ml \xC2\xB7 Target %d\xC2\xB0", pouredMl, targetDegrees);
        else
            std::snprintf(buf, sizeof(buf), "Target %d\xC2\xB0", targetDegrees);
        setTarget(buf);
        const float f = warm_up::colourFraction(temp, target);
        const bool hot = temp + kSteamReadyC > target;
        const lv_color_t c = hot ? kCream : mix(kCold, kHot, std::round(f * 8.0f) / 8.0f);
        const lv_color_t top = hot ? kCream : mix(c, lv_color_white(), 0.22f);
        const lv_color_t bottom = hot ? kCream : mix(c, lv_color_black(), 0.30f);
        _tint.set(top, bottom);
        if (_shownMode == MODE_STEAM) {
            const int state = hot ? 1 : 0;
            if (state != _actionState) {
                _actionState = state;
                // Steam has no start: the wand's valve is the control. The circle tells when the steam is ready, and a
                // tap on it, heating or ready, turns steam off.
                lv_obj_add_flag(_action, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_set_style_bg_opa(_action, hot ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
                lv_obj_set_style_bg_opa(_action, hot ? LV_OPA_COVER : LV_OPA_40, LV_STATE_PRESSED);
                lv_label_set_text(_actionGlyph, "");
                lv_obj_set_style_img_recolor(_actionPuff, hot ? lv_color_black() : kCream, 0);
                setHidden(_actionPuff, false);
            }
            showBadge(hot ? "Ready" : "Heating", activity::steaming(), hot ? 1.0f : f);
        } else {
            setAction(pouring);
            if (pouring)
                showBadge("Pouring", activity::steaming(), -1.0f);
            else
                showBadge(nullptr, kCream, 0.0f);
        }
    }
}

// Whether water pours now. Counts each pour from its own start, with the controller's estimate from its pump model.
bool DrinksMode::updatePour() {
    std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
    Process *p = _controller->getProcess();
    if (p == nullptr || p->getType() != MODE_WATER || !p->isActive())
        return false;
    const unsigned long started = static_cast<PumpProcess *>(p)->started;
    if (started != _pourStarted) {
        _pourStarted = started;
        _pouredMl = 0.0f;
    }
    // The controller clears its count as the pour ends, which must not clear this one.
    _pouredMl = std::max(_pouredMl, _controller->getCurrentWaterPumped());
    return true;
}

void DrinksMode::setNumber(const char *text, bool temperature) {
    // The same digits can change from ml to degrees, and with that their colour
    if (!setText(_number, text) && temperature == _numberIsTemperature)
        return;
    _numberIsTemperature = temperature;
    lv_obj_update_layout(_number);
    const int w = lv_obj_get_width(_number);
    const int h = lv_obj_get_height(_number);
    const int x = kWidth / 2 - w / 2;
    lv_obj_set_pos(_number, x, kNumberY - h / 2);
    lv_obj_update_layout(_unit);
    lv_obj_set_pos(_unit, x + w + 4, kNumberY + h / 2 - lv_obj_get_height(_unit) - 18);
    // Multiplied over black, the tint leaves the black as it is: it may cover the whole label.
    setHidden(_tint.obj(), !temperature);
    lv_obj_set_style_text_color(_number, temperature ? lv_color_white() : kCream, 0);
    if (temperature) {
        lv_obj_set_size(_tint.obj(), w, h);
        lv_obj_set_pos(_tint.obj(), x, kNumberY - h / 2);
    }
}

void DrinksMode::setTarget(const char *text) {
    if (!setText(_target, text))
        return;
    lv_obj_update_layout(_target);
    centreAt(_target, kWidth / 2, kTargetY);
}

void DrinksMode::stepGrind(int direction) {
    // By the unit the screen shows: upstream's raise and lower pick grams whenever any scale is there, also one the
    // grind does not use.
    Settings &settings = _controller->getSettings();
    if (grindByWeight())
        _controller->setTargetGrindVolume(
            std::clamp(settings.getTargetGrindVolume() + 0.5 * direction, BREW_MIN_VOLUMETRIC, BREW_MAX_VOLUMETRIC));
    else
        _controller->setTargetGrindDuration(
            std::clamp(settings.getTargetGrindDuration() + 1000 * direction, BREW_MIN_DURATION_MS, BREW_MAX_DURATION_MS));
}

void DrinksMode::setAction(bool running) {
    const int state = running ? 3 : 2;
    if (state == _actionState)
        return;
    _actionState = state;
    setHidden(_actionPuff, true);
    lv_obj_add_flag(_action, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(_action, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(_action, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(_actionGlyph, running ? kStopRed : lv_color_black(), 0);
    lv_label_set_text(_actionGlyph, running ? LV_SYMBOL_STOP : LV_SYMBOL_PLAY);
    lv_obj_align(_actionGlyph, LV_ALIGN_CENTER, running ? 0 : 3, 0);
    lv_label_set_text(_actionLabel, running ? "Stop" : "Start");
    lv_obj_update_layout(_actionLabel);
    centreAt(_actionLabel, kColumnX[3], kNameY);
}

void DrinksMode::showBadge(const char *word, lv_color_t colour, float progress) {
    // The pill takes the place of the word under the action.
    if (word == nullptr)
        _badge.hide();
    else
        _badge.show(word, colour, progress);
    setHidden(_actionLabel, word != nullptr);
}

void DrinksMode::leave() {
    if (_controller->isActive())
        _controller->deactivate(); // steam, water or the grind stops before the drinks come back
    _controller->setMode(MODE_BREW);
}

void DrinksMode::onGesture(lv_event_t *e) {
    auto *self = static_cast<DrinksMode *>(lv_event_get_user_data(e));
    if (lv_indev_get_gesture_dir(lv_indev_get_act()) != LV_DIR_TOP)
        return;
    lv_indev_wait_release(lv_indev_get_act());
    self->leave();
}

void DrinksMode::onMinus(lv_event_t *e) {
    auto *self = static_cast<DrinksMode *>(lv_event_get_user_data(e));
    if (self->_shownMode == MODE_GRIND)
        self->stepGrind(-1);
    else
        self->_controller->lowerTemp();
    self->_lastUpdateMs = lv_tick_get() - kUpdateMs;
}

void DrinksMode::onPlus(lv_event_t *e) {
    auto *self = static_cast<DrinksMode *>(lv_event_get_user_data(e));
    if (self->_shownMode == MODE_GRIND)
        self->stepGrind(1);
    else
        self->_controller->raiseTemp();
    self->_lastUpdateMs = lv_tick_get() - kUpdateMs;
}

void DrinksMode::onAction(lv_event_t *e) {
    // Stop on the press, as the shot's; Start on a tap's lift, so that a swipe begun on it runs nothing. Steam goes off on
    // the lift too: a finger still down as the shot's summary gives way to this screen must not turn it off.
    auto *self = static_cast<DrinksMode *>(lv_event_get_user_data(e));
    const bool press = lv_event_get_code(e) == LV_EVENT_PRESSED;
    if (press && self->_actionState == 3) {
        if (self->_shownMode == MODE_GRIND)
            self->_controller->deactivateGrind();
        else
            self->_controller->deactivate();
        lv_indev_wait_release(lv_indev_get_act()); // its release starts nothing
    } else if (!press && self->_actionState == 2 && !restedTouch()) {
        if (self->_shownMode == MODE_GRIND)
            self->_controller->activateGrind();
        else
            self->_controller->activate();
    } else if (!press && self->_shownMode == MODE_STEAM) {
        self->leave();
    }
    self->_lastUpdateMs = lv_tick_get() - kUpdateMs;
}

#endif // GM_DRINKS
