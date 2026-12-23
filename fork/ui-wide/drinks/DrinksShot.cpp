#include "DrinksShot.h"

#include "DrinksAssets.h"
#include "DrinksGraph.h"
#include "DrinksWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <display/core/Controller.h>
#include <display/core/ProfileManager.h>
#include <display/core/constants.h>
#include <display/core/process/BrewProcess.h>
#include <display/ui/default/DefaultUI.h>
#include <display/ui/default/eez/eez-flow.h>

namespace {

using namespace drinks_ui;

constexpr uint32_t kUpdateMs = 250;
constexpr uint32_t kDoneShownMs = 10000;
constexpr uint32_t kReadyShownMs = 60000; // the brew screen untouched goes back to the drinks
constexpr uint32_t kLearnGraceMs = 500;   // five of the logic task's passes
constexpr int kNameY = 162 - kTop;
constexpr int kSubY = 180 - kTop;
constexpr int kNumberY = 92 - kTop;
constexpr int kFoamBox = 20;     // the wave's own box: its centre line sits on the coffee's top
constexpr int kFoamAmp = 3;      // px either side of the centre line
constexpr uint32_t kFoamMs = 20; // the wave's frame time

const lv_color_t kCream = cream();
const lv_color_t kCoffeeTop = lv_color_hex(0x6B4423);
const lv_color_t kCoffeeBottom = lv_color_hex(0x24120A);
const lv_color_t kCrema = lv_color_hex(0xC8955A);
const lv_color_t kCremaLight = lv_color_hex(0xE6C08C);
const lv_color_t kStopRed = lv_color_hex(0xC0392B);
const lv_color_t kMuted = lv_color_hex(0xB8AFA4);

// The graph button's sketch of a rising line, in its own 84 px box.
const lv_point_t kGraphSketch[] = {{24, 52}, {36, 40}, {44, 46}, {60, 30}};

} // namespace

DrinksShot::DrinksShot(Controller *controller, DefaultUI *ui) : _controller(controller), _ui(ui) {}

void DrinksShot::init() {
    _root = plain(lv_layer_top());
    lv_obj_set_size(_root, kWidth, kHeight);
    lv_obj_set_pos(_root, 0, kTop);
    lv_obj_set_style_bg_color(_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(_root, onRootClicked, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(_root, onRootClicked, LV_EVENT_GESTURE, this); // a swipe down leaves, as a tap does

    _coffee = plain(_root);
    lv_obj_clear_flag(_coffee, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_width(_coffee, kWidth);
    lv_obj_set_style_bg_opa(_coffee, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(_coffee, kCoffeeTop, 0);
    lv_obj_set_style_bg_grad_color(_coffee, kCoffeeBottom, 0);
    lv_obj_set_style_bg_grad_dir(_coffee, LV_GRAD_DIR_VER, 0);
    auto wave = [this](lv_point_t *points, int width, lv_color_t color) {
        lv_obj_t *line = lv_line_create(_root);
        lv_obj_clear_flag(line, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(line, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_set_size(line, kWidth, kFoamBox);
        lv_obj_set_style_line_width(line, width, 0);
        lv_obj_set_style_line_color(line, color, 0);
        lv_obj_set_style_line_rounded(line, true, 0);
        lv_line_set_points(line, points, kFoamPoints);
        return line;
    };
    _foam = wave(_foamPts, 8, kCrema);
    _foamLight = wave(_foamLightPts, 3, kCremaLight);
    for (auto &bubble : _bubbles) {
        bubble = plain(_root);
        lv_obj_clear_flag(bubble, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(bubble, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(bubble, kCremaLight, 0);
        lv_obj_set_style_bg_opa(bubble, 210, 0);
        const int i = static_cast<int>(&bubble - _bubbles);
        const int d = 4 + (i * 3) % 4;
        lv_obj_set_size(bubble, d, d);
    }
    _foamTimer = lv_timer_create(onFoamTimer, kFoamMs, this);
    lv_timer_pause(_foamTimer);

    // Left: the drink, where the home shows its first column.
    _icon = lv_img_create(_root);
    lv_obj_set_style_img_recolor(_icon, kCream, 0);
    lv_obj_set_style_img_recolor_opa(_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(_icon, LV_OBJ_FLAG_EVENT_BUBBLE);
    _name = label(_root, &drinks_font_text_24, kCream);
    _profile = label(_root, &drinks_font_text_20, kMuted);
    // A long name rolls within its column rather than running into the weight.
    for (lv_obj_t *l : {_name, _profile}) {
        lv_obj_set_width(l, kWidth / 4 - 8);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        rolling(l);
    }

    // Centre: the weight, big.
    _number = label(_root, &drinks_font_number_96, kCream);
    lv_obj_set_style_text_letter_space(_number, -3, 0);
    _unit = label(_root, &drinks_font_text_16, kCream);
    _sub = label(_root, &drinks_font_text_16, kCream);
    _homeIn = label(_root, &drinks_font_text_14, kMuted);

    // Right: stop while it runs, the graph once it is done.
    _stop = circle(_root, kButtonD, kColumnX[3], kButtonY);
    lv_obj_set_style_bg_color(_stop, kCream, 0);
    lv_obj_set_style_bg_opa(_stop, LV_OPA_COVER, 0);
    lv_obj_add_flag(_stop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_stop, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(_stop, onStop, LV_EVENT_CLICKED, this);
    lv_obj_t *square = plain(_stop);
    lv_obj_set_size(square, 28, 28);
    lv_obj_set_style_radius(square, 5, 0);
    lv_obj_set_style_bg_color(square, kStopRed, 0);
    lv_obj_set_style_bg_opa(square, LV_OPA_COVER, 0);
    lv_obj_center(square);

    // Before the shot: start, as the brew switch does.
    _start = circle(_root, kButtonD, kColumnX[3], kButtonY);
    lv_obj_set_style_bg_color(_start, kCream, 0);
    lv_obj_set_style_bg_opa(_start, LV_OPA_COVER, 0);
    lv_obj_add_flag(_start, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_start, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(_start, onStart, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(_start, onStart, LV_EVENT_PRESSED, this);
    lv_obj_t *play = label(_start, &lv_font_montserrat_34, lv_color_black());
    lv_label_set_text(play, LV_SYMBOL_PLAY);
    lv_obj_align(play, LV_ALIGN_CENTER, 3, 0);
    // Where the swipe goes: down, back to the drinks.
    _backHint = label(_root, &lv_font_montserrat_14, lv_color_hex(0x8A8F99));
    lv_label_set_text(_backHint, LV_SYMBOL_DOWN);
    lv_obj_update_layout(_backHint);
    centreAt(_backHint, kWidth / 2, 9);
    _startLabel = label(_root, &drinks_font_text_14, kCream);
    lv_label_set_text(_startLabel, "Start");
    lv_obj_update_layout(_startLabel);
    centreAt(_startLabel, kColumnX[3], kNameY);

    _graphButton = circle(_root, kButtonD, kColumnX[3], kButtonY);
    lv_obj_set_style_border_width(_graphButton, 2, 0);
    lv_obj_set_style_border_color(_graphButton, kCream, 0);
    lv_obj_add_flag(_graphButton, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_graphButton, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(_graphButton, onGraph, LV_EVENT_CLICKED, this);
    lv_obj_t *sketch = lv_line_create(_graphButton);
    lv_line_set_points(sketch, kGraphSketch, sizeof(kGraphSketch) / sizeof(kGraphSketch[0]));
    lv_obj_set_style_line_width(sketch, 3, 0);
    lv_obj_set_style_line_color(sketch, kCream, 0);
    lv_obj_set_style_line_rounded(sketch, true, 0);
    lv_obj_set_pos(sketch, -2, -2); // the border's width
    _graphLabel = label(_root, &drinks_font_text_14, kCream);
    lv_label_set_text(_graphLabel, "Graph");
    lv_obj_update_layout(_graphLabel);
    centreAt(_graphLabel, kColumnX[3], kNameY);
    // The caption opens the graph too, rather than counting as a tap on the summary.
    lv_obj_add_flag(_graphLabel, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_graphLabel, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_ext_click_area(_graphLabel, 8);
    lv_obj_add_event_cb(_graphLabel, onGraph, LV_EVENT_CLICKED, this);

    _graph = new DrinksGraph(_root, [this] { goHome(); });
    show(View::Hidden);
}

void DrinksShot::show(View view) {
    _view = view;
    if (view == View::Hidden) {
        lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
        lv_timer_pause(_foamTimer);
        return;
    }
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(_root);
    const bool running = view == View::Running;
    const bool done = view == View::Done;
    const bool ready = view == View::Ready;
    if (ready || done) {
        lv_obj_clear_flag(_backHint, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(_backHint, LV_OBJ_FLAG_HIDDEN);
    }
    if (ready) {
        lv_obj_clear_flag(_start, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(_startLabel, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(_start, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(_startLabel, LV_OBJ_FLAG_HIDDEN);
    }
    if (running) {
        lv_obj_clear_flag(_stop, LV_OBJ_FLAG_HIDDEN);
        lv_timer_resume(_foamTimer);
    } else {
        lv_obj_add_flag(_stop, LV_OBJ_FLAG_HIDDEN);
        lv_timer_pause(_foamTimer);
    }
    if (done) {
        lv_obj_clear_flag(_graphButton, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(_graphLabel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(_homeIn, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(_graphButton, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(_graphLabel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(_homeIn, LV_OBJ_FLAG_HIDDEN);
    }
    if (view == View::Graph) {
        char title[80];
        std::snprintf(title, sizeof(title), "%s \xC2\xB7 %lu s \xC2\xB7 %.1f g", lv_label_get_text(_name),
                      static_cast<unsigned long>(_elapsedMs / 1000), _weight);
        _graph->show(title, _trace);
    } else {
        _graph->hide();
    }
}

// Back to the brew screen, where the drinks home shows. The controller drops the finished shot only once the brew
// has settled (loop()), so that a quick tap does not cut short the brew-delay learning or the history's weight
// recording.
void DrinksShot::goHome() {
    show(View::Hidden);
    _clearPending = true;
    _completeSinceMs = 0;
    // As upstream does when a brew is cleared; a drink that steams afterwards has already left for the steam screen.
    if (eez_flow_get_current_screen() == SCREEN_ID_STATUS_SCREEN)
        _ui->changeScreen(SCREEN_ID_BREW_SCREEN);
}

void DrinksShot::clearWhenSettled(uint32_t now) {
    if (!_clearPending)
        return;
    if (now - _doneAtMs < kDoneShownMs) {
        bool complete;
        {
            std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
            Process *last = _controller->getLastProcess();
            complete = last == nullptr || last->isComplete();
        }
        if (!complete) {
            _completeSinceMs = 0;
            return;
        }
        // isComplete() turns true on time alone; the logic task (every 100 ms) learns the brew delay from it after.
        if (_completeSinceMs == 0)
            _completeSinceMs = now == 0 ? 1 : now;
        if (now - _completeSinceMs < kLearnGraceMs)
            return;
    }
    _clearPending = false;
    _completeSinceMs = 0;
    _controller->clear();
}

void DrinksShot::setFill(float f) {
    const int h = static_cast<int>(f * kHeight + 0.5f);
    // A change of the coffee's height redraws all of it, so only when it rose by a pixel.
    if (h != lv_obj_get_height(_coffee) || _surfaceY != kHeight - h) {
        lv_obj_set_height(_coffee, h);
        lv_obj_set_y(_coffee, kHeight - h);
        _surfaceY = kHeight - h;
    }
    const bool foam = h > 0 && h < kHeight;
    for (lv_obj_t *o : {_foam, _foamLight})
        setHidden(o, !foam);
    for (lv_obj_t *o : _bubbles)
        setHidden(o, !foam);
}

void DrinksShot::drawFoam() {
    // Two waves that travel opposite ways make the surface sway rather than scroll; the bubbles ride the main one.
    // Ten minutes around: a float of a long uptime in seconds would step coarser than a frame.
    const float t = (lv_tick_get() % 600000u) / 1000.0f;
    constexpr float kTwoPi = 6.2831853f;
    auto surface = [t, kTwoPi](float x) {
        return kFoamAmp *
               (0.65f * std::sin(kTwoPi * (x / 190.0f - t * 0.35f)) + 0.35f * std::sin(kTwoPi * (x / 97.0f + t * 0.5f)));
    };
    for (int i = 0; i < kFoamPoints; i++) {
        const float x = i * (kWidth / static_cast<float>(kFoamPoints - 1));
        _foamPts[i] = {static_cast<lv_coord_t>(x), static_cast<lv_coord_t>(kFoamBox / 2 + surface(x))};
        _foamLightPts[i] = {static_cast<lv_coord_t>(x), static_cast<lv_coord_t>(kFoamBox / 2 - 2 + surface(x + 23.0f))};
    }
    setY(_foam, _surfaceY - kFoamBox / 2);
    setY(_foamLight, _surfaceY - kFoamBox / 2);
    lv_line_set_points(_foam, _foamPts, kFoamPoints);
    lv_line_set_points(_foamLight, _foamLightPts, kFoamPoints);
    for (int i = 0; i < kBubbles; i++) {
        const int d = lv_obj_get_width(_bubbles[i]);
        const float speed = 9.0f + (i % 3) * 5.0f;
        const float x = std::fmod(i * 83.0f + t * speed, static_cast<float>(kWidth + 20)) - 10.0f;
        lv_obj_set_pos(_bubbles[i], static_cast<lv_coord_t>(x - d / 2.0f),
                       static_cast<lv_coord_t>(_surfaceY + surface(x) + 1 + (i % 2) * 2 - d / 2.0f));
    }
}

void DrinksShot::onFoamTimer(lv_timer_t *t) {
    auto *self = static_cast<DrinksShot *>(t->user_data);
    if (!lv_obj_has_flag(self->_foam, LV_OBJ_FLAG_HIDDEN))
        self->drawFoam();
}

void DrinksShot::startRun(const std::string &name, const std::string &profile, const lv_img_dsc_t *icon) {
    _trace.start();
    _weight = 0.0f;
    _elapsedMs = 0;
    lv_img_set_src(_icon, icon);
    lv_obj_update_layout(_icon);
    centreAt(_icon, kColumnX[0], kButtonY);
    lv_label_set_text(_name, name.c_str());
    lv_label_set_text(_profile, profile.c_str());
    lv_obj_update_layout(_name);
    lv_obj_update_layout(_profile);
    centreAt(_name, kColumnX[0], kNameY + 2);
    centreAt(_profile, kColumnX[0], kSubY + 10);
    show(View::Running);
}

void DrinksShot::open(const drinks::Drink &drink) {
    // The drink is applied: the selected profile carries its weight.
    float target = 0.0f;
    std::string profile;
    {
        Profile &p = _controller->getProfileManager()->getSelectedProfile();
        // As the shot will: a weight target only with something to weigh it.
        target = p.isVolumetric() && _controller->isVolumetricAvailable() ? p.getTotalVolume() : 0.0f;
        profile = p.label.c_str();
    }
    lv_img_set_src(_icon, drinkIconImage(drinks::iconFor(drink, target)));
    lv_obj_update_layout(_icon);
    centreAt(_icon, kColumnX[0], kButtonY);
    lv_label_set_text(_name, drink.name.c_str());
    lv_label_set_text(_profile, profile.c_str());
    lv_obj_update_layout(_name);
    lv_obj_update_layout(_profile);
    centreAt(_name, kColumnX[0], kNameY + 2);
    centreAt(_profile, kColumnX[0], kSubY + 10);

    char buf[32];
    if (target > 0.0f) {
        std::snprintf(buf, sizeof(buf), "%.0f", target);
        lv_label_set_text(_number, buf);
        lv_label_set_text(_unit, "g");
    } else {
        lv_label_set_text(_number, "");
        lv_label_set_text(_unit, "");
    }
    std::snprintf(buf, sizeof(buf),
                  "%.0f \xC2\xB0"
                  "C",
                  _controller->getTargetTemp());
    lv_obj_set_style_text_font(_sub, &drinks_font_value_28, 0); // the target, as big as the home shows it
    lv_label_set_text(_sub, buf);
    lv_obj_update_layout(_root);
    centreAt(_number, kWidth / 2 - lv_obj_get_width(_unit) / 2 - 3, kNumberY);
    lv_obj_align_to(_unit, _number, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -16);
    centreAt(_sub, kWidth / 2, kSubY - 6);
    setFill(0.0f);
    _readyAtMs = lv_tick_get();
    _drinkId = drink.id;
    show(View::Ready);
}

void DrinksShot::updateRunning() {
    // Only what changed: each redraw over the coffee costs the wave frames.
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", _weight);
    bool moved = setText(_number, buf);
    if (_targetWeight > 0.0f)
        std::snprintf(buf, sizeof(buf), "/ %.0f g", _targetWeight);
    else
        std::snprintf(buf, sizeof(buf), "g");
    moved = setText(_unit, buf) || moved;
    std::snprintf(buf, sizeof(buf), "%lu s", static_cast<unsigned long>(_elapsedMs / 1000));
    if (lv_obj_get_style_text_font(_sub, LV_PART_MAIN) != &drinks_font_text_16) {
        lv_obj_set_style_text_font(_sub, &drinks_font_text_16, 0);
        lv_label_set_text(_sub, "");
    }
    const bool subMoved = setText(_sub, buf);
    if (moved || subMoved) {
        lv_obj_update_layout(_root);
        if (moved) {
            centreAt(_number, kWidth / 2 - lv_obj_get_width(_unit) / 2 - 3, kNumberY);
            lv_obj_align_to(_unit, _number, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -16);
        }
        if (subMoved)
            centreAt(_sub, kWidth / 2, kSubY - 6);
    }
    setFill(shot_trace::fill(_weight, _targetWeight, _elapsedMs / 1000.0f, _totalS));
}

void DrinksShot::updateDone(uint32_t now) {
    char buf[64];
    const uint32_t shownMs = now - _doneAtMs;
    std::snprintf(buf, sizeof(buf), "Home in %lu s",
                  static_cast<unsigned long>((kDoneShownMs - std::min(shownMs, kDoneShownMs) + 999) / 1000));
    lv_label_set_text(_homeIn, buf);
    lv_obj_update_layout(_homeIn);
    centreAt(_homeIn, kWidth / 2, 200 - kTop);
}

void DrinksShot::loop() {
    if (_root == nullptr)
        return;
    const uint32_t now = lv_tick_get();
    if (now - _lastUpdateMs < kUpdateMs)
        return;
    _lastUpdateMs = now;

    std::string startName, startProfile;
    const lv_img_dsc_t *startIcon = nullptr;
    bool running = false;
    {
        // The logic, AsyncTCP and BLE tasks replace the process at any time; hold the lock across every read.
        std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
        // A stopped brew moves to the last process and may still call itself active; only the current one runs.
        Process *current = _controller->getProcess();
        Process *process = current != nullptr || !_trackedRun ? current : _controller->getLastProcess();
        auto *bp = process != nullptr && process->getType() == MODE_BREW ? static_cast<BrewProcess *>(process) : nullptr;
        running = bp != nullptr && process == current && bp->isActive() && !bp->profile.utility;
        if (running && !_trackedRun) {
            _targetWeight = bp->target == ProcessTarget::VOLUMETRIC ? static_cast<float>(bp->getBrewVolume()) : 0.0f;
            _totalS = bp->getTotalDuration() / 1000.0f;
            _dose = bp->profile.dose;
            // The selected drink names the shot when it brews this profile; else the profile does.
            drinks::Drink drink;
            DrinkStore *store = _controller->getDrinkStore();
            if (store != nullptr && store->selected(drink) && drink.profileId == bp->profile.id.c_str()) {
                startName = drink.name;
                startIcon = drinkIconImage(drinks::iconFor(drink, _targetWeight));
            } else {
                startName = bp->profile.label.c_str();
                drinks::Drink plainDrink;
                startIcon = drinkIconImage(drinks::iconFor(plainDrink, _targetWeight));
            }
            startProfile = bp->profile.label.c_str();
        }
        if (bp != nullptr && (running || _trackedRun)) {
            _weight = static_cast<float>(bp->currentVolume);
            const unsigned long end = running || bp->finished == 0 ? ::millis() : bp->finished;
            _elapsedMs = bp->processStarted > 0 && end >= bp->processStarted ? end - bp->processStarted : 0;
        }
    }

    if (running)
        _clearPending = false; // a new brew: the last one is already dropped
    else
        clearWhenSettled(now);
    if (running && !_trackedRun) {
        _trackedRun = true;
        startRun(startName, startProfile, startIcon);
    }
    if (running) {
        _trace.add({_elapsedMs, _controller->getCurrentPressure(), _controller->getCurrentPuckFlow(), _weight,
                    _controller->getCurrentTemp()});
        updateRunning();
        return;
    }
    if (_trackedRun) {
        // The brew just ended: the summary.
        _trackedRun = false;
        _trace.add({_elapsedMs, _controller->getCurrentPressure(), _controller->getCurrentPuckFlow(), _weight,
                    _controller->getCurrentTemp()});
        updateRunning();
        setFill(1.0f);
        char buf[80];
        const float ratio = shot_trace::ratio(_weight, _dose);
        if (ratio > 0.0f)
            std::snprintf(buf, sizeof(buf), "%lu s \xC2\xB7 1:%.1f \xC2\xB7 peak %.1f bar",
                          static_cast<unsigned long>(_elapsedMs / 1000), ratio, _trace.peakPressure());
        else
            std::snprintf(buf, sizeof(buf), "%lu s \xC2\xB7 peak %.1f bar", static_cast<unsigned long>(_elapsedMs / 1000),
                          _trace.peakPressure());
        lv_label_set_text(_sub, buf);
        lv_label_set_text(_unit, "g");
        lv_obj_update_layout(_root);
        centreAt(_number, kWidth / 2 - lv_obj_get_width(_unit) / 2 - 3, kNumberY);
        lv_obj_align_to(_unit, _number, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -16);
        centreAt(_sub, kWidth / 2, kSubY - 6);
        _doneAtMs = now;
        show(View::Done);
    }
    // A steam drink switches to steam as its shot ends; its summary stays.
    const int mode = _controller->getMode();
    if (_view != View::Hidden && ((mode != MODE_BREW && mode != MODE_STEAM) || _controller->isErrorState())) {
        show(View::Hidden);
        return;
    }
    if (_view == View::Ready && (mode != MODE_BREW || _ui->isBrewConfirmVisible() || now - _readyAtMs >= kReadyShownMs)) {
        show(View::Hidden);
        return;
    }
    if (_view == View::Done) {
        if (now - _doneAtMs >= kDoneShownMs)
            goHome();
        else
            updateDone(now);
    }
}

void DrinksShot::onRootClicked(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    if (lv_event_get_code(e) == LV_EVENT_GESTURE) {
        if (lv_indev_get_gesture_dir(lv_indev_get_act()) != LV_DIR_BOTTOM)
            return;
        if (self->_view != View::Ready && self->_view != View::Done)
            return; // elsewhere the swipe means nothing, so it must not swallow a press on Stop or Back
        lv_indev_wait_release(lv_indev_get_act()); // no click on what the swipe started on
    }
    if (self->_view == View::Done)
        self->goHome();
    else if (self->_view == View::Ready)
        self->show(View::Hidden); // back to the drinks
}

void DrinksShot::onStop(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    self->_controller->deactivate();
}

void DrinksShot::onStart(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    // A slow swipe sends no gesture and ends in a click on the button it began on: it is a swipe, never a start.
    lv_indev_t *indev = lv_indev_get_act();
    lv_point_t at{0, 0};
    if (indev != nullptr)
        lv_indev_get_point(indev, &at);
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        self->_startPress = at;
        return;
    }
    if (std::abs(at.x - self->_startPress.x) > 30 || std::abs(at.y - self->_startPress.y) > 30)
        return;
    // Applied again: the profile may have been changed elsewhere while the screen was open.
    if (!self->_controller->selectDrink(self->_drinkId)) {
        self->show(View::Hidden);
        return;
    }
    self->_controller->activate(); // the next loop() sees the brew and runs the shot from here
}

void DrinksShot::onGraph(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    self->show(View::Graph);
}
