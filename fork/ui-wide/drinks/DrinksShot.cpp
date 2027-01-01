// Built only with the drinks UI: the wide envs without it compile this folder too.
#if defined(GM_DRINKS)

#include "DrinksShot.h"
#include <WideUiFirst.h> // the wide layout's objects, ahead of upstream's same-guarded headers

#include "DrinksAssets.h"
#include "DrinksGraph.h"
#include "DrinksRest.h"
#include "DrinksWidgets.h"
#include <DrinksPlugin.h>
#include <GroupView.h>
#include <GuardView.h>
#include <ProfilePlan.h>
#include <ToolRunCleanup.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <display/core/Controller.h>
#include <display/core/ProfileManager.h>
#include <display/core/constants.h>
#include <display/core/process/BrewProcess.h>
#include <display/core/process/GrindProcess.h>
#include <display/ui/default/DefaultUI.h>
#include <display/util/PsramStlAllocator.h>
#include <string_view>
#include <vector>

namespace {

using namespace drinks_ui;

constexpr uint32_t kUpdateMs = 250;
constexpr uint32_t kDoneShownMs = 30000;
// A drink that steams afterwards: the summary gives way to the steam screen sooner, so that the steam shows as the next
// step (Petr, 2026-12-24, who read the summary on top as no steam at all).
constexpr uint32_t kDoneBeforeSteamMs = 5000;
constexpr uint32_t kReadyShownMs = 60000; // the brew screen untouched goes back to the drinks
// One tap opens a drink, and the last drink's column lies under Start: the second tap of a double tap must not brew.
constexpr uint32_t kOpenGraceMs = 400;
constexpr uint32_t kLearnGraceMs = 500; // five of the logic task's passes
constexpr int kNameY = 162 - kTop;      // under a button: Start, Graph, the drink's name
constexpr int kCaptionY = 206 - kTop;   // the profile
constexpr int kCaptionW = 320;          // between the drink's name and the right column
constexpr int kNameW = 132;             // "Cappuccino" on one line
constexpr int kHintY = 231 - kTop;
constexpr int kPillY = 174 - kTop; // the activity's pill, under Stop's ring
constexpr int kSubY = 180 - kTop;
constexpr int kNumberY = 92 - kTop;
constexpr int kFoamAmp = 3;              // px either side of the coffee's level
constexpr int kTenthsX = kWidth / 2 + 6; // the tenths' left edge while a shot shows them
constexpr int kCremaPx = 7;              // the crema's depth under the wave
constexpr int kBandAbovePx = 6;          // what a frame of the wave redraws above the level
constexpr int kBandBelowPx = 15;         // and below it: the crema follows the wave down
constexpr uint32_t kLeaveMs = 1500;      // the summary waits at most this long for the drinks to come up
constexpr int kTapSlopPx = 30;           // movement under this is still a tap
constexpr uint32_t kFoamMs = 20;         // the wave's frame time

const lv_color_t kCream = cream();
constexpr uint32_t kCoffeeTopRgb = 0x6B4423;
constexpr uint32_t kCoffeeBottomRgb = 0x24120A;
const lv_color_t kCrema = lv_color_hex(0xC8955A);
const lv_color_t kCremaLight = lv_color_hex(0xE6C08C);
const lv_color_t kStopRed = lv_color_hex(0xC0392B);
const lv_color_t kMuted = creamMuted();
const lv_color_t kPressedCream = lv_color_hex(0xA89F94);
const lv_color_t kTooHot = lv_color_hex(0xE04A1E);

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
    lv_obj_add_event_cb(_root, onTrack, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(_root, onTrack, LV_EVENT_PRESSING, this);
    lv_obj_add_event_cb(_root, onRootClicked, LV_EVENT_GESTURE, this); // a swipe up leaves, as a tap does

    _coffee = plain(_root);
    lv_obj_clear_flag(_coffee, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(_coffee, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_size(_coffee, kWidth, kHeight);
    lv_obj_add_event_cb(_coffee, onDrawCoffee, LV_EVENT_DRAW_MAIN, this);
    _surfaceY = kHeight;
    _foamTimer = lv_timer_create(onFoamTimer, kFoamMs, this);
    lv_timer_pause(_foamTimer);

    // Left: the drink, where the home shows its first column.
    _icon = lv_img_create(_root);
    lv_obj_set_style_img_recolor(_icon, kCream, 0);
    lv_obj_set_style_img_recolor_opa(_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(_icon, LV_OBJ_FLAG_EVENT_BUBBLE);
    // The drink's name under its icon, as the home shows it.
    _name = label(_root, &drinks_font_text_21, kCream);
    lv_obj_set_style_text_align(_name, LV_TEXT_ALIGN_CENTER, 0);
    _profile = label(_root, &drinks_font_text_20, kMuted);
    lv_obj_add_flag(_profile, LV_OBJ_FLAG_HIDDEN);
    // Under the middle: the profile, and the pressure while it brews; between the side columns.
    _caption = label(_root, &drinks_font_text_24, kCream);
    lv_obj_set_width(_caption, kCaptionW);
    lv_obj_set_style_text_align(_caption, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(_caption, LV_LABEL_LONG_DOT);

    // Centre: the weight, big.
    _number = label(_root, &drinks_font_number_96, kCream);
    lv_obj_set_style_text_letter_space(_number, -3, 0);
    // The tenths are a label of their own, of a fixed width: while a shot runs only they change most updates, and
    // they redraw alone, in place.
    _tenths = label(_root, &drinks_font_number_96, kCream);
    lv_obj_set_style_text_align(_tenths, LV_TEXT_ALIGN_LEFT, 0);
    lv_point_t digit;
    lv_txt_get_size(&digit, "8", &drinks_font_number_96, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_width(_tenths, digit.x + 2);
    _unit = label(_root, &drinks_font_text_16, kCream);
    _sub = label(_root, &drinks_font_text_16, kCream);

    // Right: stop while it runs, the graph once it is done.
    _stop = circle(_root, kButtonD, kColumnX[3], kButtonY);
    lv_obj_set_style_bg_color(_stop, kCream, 0);
    lv_obj_set_style_bg_opa(_stop, LV_OPA_COVER, 0);
    lv_obj_add_flag(_stop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_stop, LV_OBJ_FLAG_EVENT_BUBBLE);
    // On the press: a click would stop the shot only on release. The release that follows goes to this button, hidden
    // by then, never to the Graph button that takes its place.
    lv_obj_add_event_cb(_stop, onStop, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(_stop, onStop, LV_EVENT_RELEASED, this);
    lv_obj_add_event_cb(_stop, onStop, LV_EVENT_PRESS_LOST, this);
    lv_obj_set_style_bg_color(_stop, kPressedCream, LV_STATE_PRESSED);
    lv_obj_set_style_transform_width(_stop, -4, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(_stop, -4, LV_STATE_PRESSED);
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
    lv_obj_set_ext_click_area(_start, 16);
    lv_obj_add_event_cb(_start, onTrack, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(_start, onTrack, LV_EVENT_PRESSING, this);
    lv_obj_set_style_bg_color(_start, kPressedCream, LV_STATE_PRESSED);
    lv_obj_set_style_transform_width(_start, -4, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(_start, -4, LV_STATE_PRESSED);
    _play = label(_start, &lv_font_montserrat_34, lv_color_black());
    lv_label_set_text(_play, LV_SYMBOL_PLAY);
    lv_obj_align(_play, LV_ALIGN_CENTER, 3, 0);
    // A boiler too hot to brew: Start cools it instead (#470).
    _snow = lv_img_create(_start);
    lv_img_set_src(_snow, &drinks_icon_snow);
    lv_obj_set_style_img_recolor(_snow, lv_color_black(), 0);
    lv_obj_set_style_img_recolor_opa(_snow, LV_OPA_COVER, 0);
    lv_obj_center(_snow);
    lv_obj_add_flag(_snow, LV_OBJ_FLAG_HIDDEN);
    // Where the swipe goes: up, back to the drinks, as the home's arrow to the menu.
    _backHint = label(_root, &lv_font_montserrat_14, creamHint());
    lv_label_set_text(_backHint, LV_SYMBOL_UP);
    lv_obj_update_layout(_backHint);
    centreAt(_backHint, kWidth / 2, kHintY);
    _startLabel = label(_root, &drinks_font_text_20, kCream);
    setStartLabel(false);

    _graphButton = circle(_root, kButtonD, kColumnX[3], kButtonY);
    lv_obj_set_style_border_width(_graphButton, 2, 0);
    lv_obj_set_style_border_color(_graphButton, kCream, 0);
    lv_obj_add_flag(_graphButton, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_graphButton, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(_graphButton, onGraph, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(_graphButton, onGraph, LV_EVENT_PRESSED, this);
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
    lv_obj_add_event_cb(_graphLabel, onGraph, LV_EVENT_PRESSED, this);

    // A steam drink's shot stopped by hand does not steam by itself: Steam stands in Graph's place for one tap.
    _steamButton = circle(_root, kButtonD, kColumnX[3], kButtonY);
    lv_obj_set_style_bg_color(_steamButton, kCream, 0);
    lv_obj_set_style_bg_opa(_steamButton, LV_OPA_COVER, 0);
    lv_obj_add_flag(_steamButton, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_steamButton, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(_steamButton, onSteam, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(_steamButton, onSteam, LV_EVENT_PRESSED, this);
    lv_obj_t *puff = lv_img_create(_steamButton);
    lv_img_set_src(puff, &drinks_icon_puff_button);
    lv_obj_set_style_img_recolor(puff, lv_color_black(), 0);
    lv_obj_set_style_img_recolor_opa(puff, LV_OPA_COVER, 0);
    lv_obj_center(puff);
    _steamLabel = label(_root, &drinks_font_text_14, kCream);
    lv_label_set_text(_steamLabel, "Steam");
    lv_obj_update_layout(_steamLabel);
    centreAt(_steamLabel, kColumnX[3], kNameY);
    lv_obj_add_flag(_steamButton, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(_steamLabel, LV_OBJ_FLAG_HIDDEN);

    _groupHint = groupHint();
    _badge.build(_root, kButtonD, kColumnX[3], kButtonY, kPillY, &drinks_font_text_16);

    _graph = new DrinksGraph(_root, [this] {
        if (_view == View::Plan)
            show(View::Ready); // the profile's graph closes onto the brew screen
        else
            goHome();
    });
    show(View::Hidden);
}

void DrinksShot::show(View view) {
    if (view != View::Done)
        _leavingSinceMs = 0; // a shot started while the summary left: it stays
    _view = view;
    if (view == View::Hidden) {
        lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
        lv_timer_pause(_foamTimer);
        tintStatusBar();
        return;
    }
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(_root);
    setChildren(view);
}

// The summary's coffee fills the cup to the top, and on up behind upstream's status bar, which this screen leaves
// uncovered: the screen under it takes the coffee's top colour while the summary shows. Otherwise the bar is on black,
// as the drinks are (Petr, 2026-12-25), not on the EEZ theme's grey.
void DrinksShot::tintStatusBar() {
    // Also while a shot runs once its coffee has reached the top.
    const bool full = _view == View::Done || (_view == View::Running && _surfaceY <= -kTop);
    lv_obj_t *screen = lv_scr_act();
    lv_obj_t *want = full ? screen : nullptr;
    // Black under the bar, as the drinks; in the Light theme the bar's texts are dark, so its own white stays.
    const lv_color_t base =
        _controller->getSettings().getThemeMode() == 1 ? lv_color_hex(theme_colors[1][1] & 0xFFFFFF) : lv_color_black();
    if (want != _tinted && _tinted != nullptr)
        lv_obj_set_style_bg_color(_tinted, base, LV_PART_MAIN);
    _tinted = want;
    // The EEZ screens set their theme's colour as a local style, and set it again on a change of theme: it is checked on
    // every pass, for whichever screen shows.
    const lv_color_t c = _tinted != nullptr ? lv_color_hex(kCoffeeTopRgb) : base;
    if (lv_color_to32(lv_obj_get_style_bg_color(screen, LV_PART_MAIN)) != lv_color_to32(c))
        lv_obj_set_style_bg_color(screen, c, LV_PART_MAIN);
}

void DrinksShot::updateGroupHint(View view) {
    const group_view::GroupView group = group_view::groupView(_controller);
    const guard_view::GuardView boiler = guard_view::guardView(_controller);
    const bool ready = view == View::Ready || view == View::Plan;
    setHidden(_groupHint,
              !setGroupHint(_groupHint, boiler, group, objects.obj0__steam_switch_on, objects.brew_dials__obj9) || !ready);
    showBoiler(ready, boiler);
    // While the boost holds shots, or the boiler is too hot with no way to cool it here, Start shows that it waits.
    // Cool stays live even while the warm-up still holds shots.
    const lv_opa_t opa = ready && !_startCools && (boiler.tooHot || group.held) ? LV_OPA_40 : LV_OPA_COVER;
    if (lv_obj_get_style_opa(_start, 0) != opa)
        lv_obj_set_style_opa(_start, opa, 0);
}

// Too hot to brew (#470): the boiler's temperature in place of the target and the limit under it. Start cools wherever a
// cooling is offered, also below that limit.
void DrinksShot::showBoiler(bool ready, const guard_view::GuardView &boiler) {
    const bool hot = ready && boiler.tooHot;
    const bool cools = ready && boiler.cooling == guard_view::GuardView::Cooling::Possible;
    if (cools != _startCools) {
        _startCools = cools;
        setHidden(_play, cools);
        setHidden(_snow, !cools);
        setStartLabel(_startGrinds);
    }
    if (!hot && !_hotShown)
        return;
    char buf[48];
    if (hot) {
        std::snprintf(buf, sizeof(buf),
                      "%d \xC2\xB0"
                      "C",
                      _ui->barDegrees());
        if (!_hotShown)
            lv_obj_set_style_text_color(_sub, kTooHot, 0);
        setText(_sub, buf);
        std::snprintf(buf, sizeof(buf),
                      boiler.cooling == guard_view::GuardView::Cooling::TankLow ? "Brew at %d\xC2\xB0 or below \xC2\xB7 tank low"
                                                                                : "Brew at %d\xC2\xB0 or below",
                      wholeDegrees(boiler.limit));
        setCaptionText(buf);
    } else {
        _hotShown = false;
        lv_obj_set_style_text_color(_sub, kCream, 0);
        if (!ready)
            return; // the shot or its summary writes its own
        std::snprintf(buf, sizeof(buf),
                      "%d \xC2\xB0"
                      "C",
                      wholeDegrees(_controller->getTargetTemp()));
        setText(_sub, buf);
        setCaptionText(_profileName.c_str());
    }
    _hotShown = hot;
    lv_obj_update_layout(_sub);
    centreAt(_sub, kWidth / 2, kSubY - 6);
}

void DrinksShot::setChildren(View view) {
    const bool running = view == View::Running;
    const bool done = view == View::Done;
    const bool ready = view == View::Ready || view == View::Plan; // the plan covers it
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
    if (running || view == View::Grinding) {
        lv_obj_clear_flag(_stop, LV_OBJ_FLAG_HIDDEN);
        if (running && !lv_obj_has_flag(_root, LV_OBJ_FLAG_HIDDEN))
            lv_timer_resume(_foamTimer);
    } else {
        lv_obj_add_flag(_stop, LV_OBJ_FLAG_HIDDEN);
        lv_timer_pause(_foamTimer);
    }
    updateGroupHint(view);
    _steamShown = done && DrinksPlugin::instance().steamOffered();
    setHidden(_graphButton, !done || _steamShown);
    setHidden(_graphLabel, !done || _steamShown);
    setHidden(_steamButton, !_steamShown);
    setHidden(_steamLabel, !_steamShown);
    if (!running && view != View::Grinding)
        _badge.hide();
    tintStatusBar();
    if (view == View::Plan) {
        // What the shot will do, as the profile picker's card shows it.
        shot_trace::Trace plan;
        std::string title = _profileName;
        {
            const Profile &p = _controller->getProfileManager()->getSelectedProfile();
            profile_plan::plan(p, plan);
            char buf[24];
            std::snprintf(buf, sizeof(buf), " \xC2\xB7 %.0f s", p.getTotalDuration());
            title += buf;
        }
        _graph->show(title.c_str(), plan, "pump %");
    } else if (view == View::Graph) {
        char title[80];
        std::snprintf(title, sizeof(title), "%s \xC2\xB7 %lu s \xC2\xB7 %.1f g", _drinkName.c_str(),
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
    // The summary stays over everything until the drinks are up: hidden now, upstream's screens would show for the
    // frames the screen change takes.
    _leavingSinceMs = lv_tick_get() == 0 ? 1 : lv_tick_get();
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

void DrinksShot::setFill(float f, bool glide) {
    // The coffee rises on up behind the status bar, whose texts stay over it, and is full as the shot ends (Petr,
    // 2026-12-24): its level runs from the screen's bottom to its very top, above this overlay's own top.
    const int h = static_cast<int>(f * (kHeight + kTop) + 0.5f);
    const int surface = kHeight - h;
    const bool foam = h > 0 && h < kHeight + kTop;
    _levelTarget = surface;
    // While the wave moves, its frames carry the level there a little at a time: a weight update can raise it
    // several pixels at once, which shows as a jerk.
    if (glide && foam && _foamOn)
        return;
    if (surface == _surfaceY && foam == _foamOn)
        return;
    // Only the rows between the old level and the new one change, with the wave's band around each. The level is
    // set first: pushRows() draws the band at once, and with the old level it would leave the old crema behind.
    const int old = _surfaceY;
    _surfaceY = surface;
    _foamOn = foam;
    invalidateRows(std::min(surface, old) - kBandAbovePx, std::max(surface, old) + kBandBelowPx);
}

void DrinksShot::invalidateRows(int top, int bottom) {
    if (top < 0)
        invalidateStrip(top);
    lv_area_t a;
    lv_obj_get_coords(_coffee, &a);
    const lv_coord_t y0 = a.y1;
    a.y1 = static_cast<lv_coord_t>(y0 + std::max(top, 0));
    a.y2 = static_cast<lv_coord_t>(y0 + std::min(bottom, kHeight - 1));
    if (a.y1 > a.y2)
        return;
    if (!pushRows(a))
        lv_obj_invalidate_area(_coffee, &a);
}

bool DrinksShot::overlay(lv_obj_t *label, Overlay &out) {
#ifdef GM_DRIVER_PUSHES_PIXELS
    lv_area_t c;
    lv_obj_get_coords(label, &c);
    const lv_font_t *font = lv_obj_get_style_text_font(label, LV_PART_MAIN);
    const lv_color_t color = lv_obj_get_style_text_color(label, LV_PART_MAIN);
    // FNV-1a over what the picture depends on.
    uint32_t sig = 2166136261u;
    auto mix = [&sig](const void *p, size_t len) {
        const auto *b = static_cast<const uint8_t *>(p);
        for (size_t k = 0; k < len; k++)
            sig = (sig ^ b[k]) * 16777619u;
    };
    const std::string_view text = lv_label_get_text(label);
    mix(text.data(), text.size());
    mix(&c, sizeof(c));
    mix(&font, sizeof(font));
    mix(&color, sizeof(color));
    // A label of more than one colour, or see-through, cannot be taken apart from its picture over black.
    if (lv_obj_get_style_opa(label, LV_PART_MAIN) < LV_OPA_MAX || lv_obj_get_style_bg_opa(label, LV_PART_MAIN) != LV_OPA_TRANSP ||
        lv_label_get_recolor(label) || color.ch.green == 0)
        return false;
    if (out.obj == label && out.sig == sig && !out.pixels.empty())
        return true;
    const uint32_t bytes = lv_snapshot_buf_size_needed(label, LV_IMG_CF_TRUE_COLOR);
    out.pixels.resize((bytes + sizeof(lv_color_t) - 1) / sizeof(lv_color_t));
    lv_img_dsc_t dsc;
    if (lv_snapshot_take_to_buf(label, LV_IMG_CF_TRUE_COLOR, &dsc, out.pixels.data(), bytes) != LV_RES_OK) {
        out.obj = nullptr;
        return false;
    }
    // The snapshot covers the label and what it draws outside itself, centred on it.
    const lv_coord_t ext = _lv_obj_get_ext_draw_size(label);
    out.area = {static_cast<lv_coord_t>(c.x1 - ext), static_cast<lv_coord_t>(c.y1 - ext),
                static_cast<lv_coord_t>(c.x1 - ext + dsc.header.w - 1), static_cast<lv_coord_t>(c.y1 - ext + dsc.header.h - 1)};
    out.obj = label;
    out.sig = sig;
    out.color = color;
    return true;
#else
    (void)label;
    (void)out;
    return false;
#endif
}

void DrinksShot::drawChildInto(lv_obj_t *child, lv_color_t *buf, const lv_area_t &part) const {
    // As lv_snapshot draws an object, but over what the buffer already holds and clipped to it: the object is drawn
    // in its state of this frame (a pressed button as pressed) over the coffee, as LVGL's own frame would have it.
    lv_area_t clip;
    lv_area_t area;
    lv_obj_get_coords(child, &area);
    lv_area_increase(&area, _lv_obj_get_ext_draw_size(child), _lv_obj_get_ext_draw_size(child));
    if (!_lv_area_intersect(&clip, &area, &part))
        return;
    lv_area_t bufArea = part;
    lv_disp_t *disp = lv_obj_get_disp(child);
    lv_disp_drv_t driver;
    lv_disp_drv_init(&driver);
    driver.hor_res = lv_disp_get_hor_res(disp);
    driver.ver_res = lv_disp_get_ver_res(disp);
    lv_disp_drv_use_generic_set_px_cb(&driver, LV_IMG_CF_TRUE_COLOR);
    lv_disp_t fake;
    lv_memset_00(&fake, sizeof(lv_disp_t));
    fake.driver = &driver;
    auto *ctx = static_cast<lv_draw_ctx_t *>(lv_mem_alloc(disp->driver->draw_ctx_size));
    if (ctx == nullptr)
        return;
    disp->driver->draw_ctx_init(&driver, ctx);
    ctx->clip_area = &clip;
    ctx->buf_area = &bufArea;
    ctx->buf = buf;
    driver.draw_ctx = ctx;
    lv_disp_t *refreshing = _lv_refr_get_disp_refreshing();
    _lv_refr_set_disp_refreshing(&fake);
    lv_obj_redraw(ctx, child);
    _lv_refr_set_disp_refreshing(refreshing);
    disp->driver->draw_ctx_deinit(&driver, ctx);
    lv_mem_free(ctx);
}

void DrinksShot::blendOverlay(const Overlay &o, lv_color_t *buf, const lv_area_t &part) const {
    // Over black the label's pixel is its colour times its coverage; the coverage comes back from the green channel,
    // the finest of RGB565, and the coffee under it shows through the rest, as LVGL would blend it.
    lv_area_t a;
    if (!_lv_area_intersect(&a, &o.area, &part))
        return;
    const int ow = lv_area_get_width(&o.area);
    const int pw = lv_area_get_width(&part);
    const uint32_t g = o.color.ch.green;
    for (lv_coord_t y = a.y1; y <= a.y2; y++) {
        const lv_color_t *src = o.pixels.data() + (y - o.area.y1) * ow + (a.x1 - o.area.x1);
        lv_color_t *dst = buf + (y - part.y1) * pw + (a.x1 - part.x1);
        for (lv_coord_t x = a.x1; x <= a.x2; x++, src++, dst++) {
            const uint32_t cover = std::min<uint32_t>(255, (src->ch.green * 255 + g / 2) / g);
            if (cover == 0)
                continue;
            *dst = cover >= 255 ? o.color : lv_color_mix(o.color, *dst, static_cast<lv_opa_t>(cover));
        }
    }
}

bool DrinksShot::pushRows(const lv_area_t &rows) {
#ifdef GM_DRIVER_PUSHES_PIXELS
    // While the shot runs, the band of coffee that moves each frame goes to the panel straight from here: LVGL would
    // draw the black behind it, the coffee, and every object over it, for each of the wave's frames. The whole
    // band is sent: labels are blended in from their kept pictures, other objects are drawn into it as they stand.
    Driver *driver = _ui->getPanelDriver();
    if (_view != View::Running || driver == nullptr || !driver->canPushPixels())
        return false;
    // The panel takes even edges: the band grows to them (it is all coffee), the free stretches shrink to them.
    lv_area_t band = rows;
    band.y1 &= ~1;
    band.y2 |= 1;
    band.y2 = std::min<lv_coord_t>(band.y2, lv_disp_get_ver_res(nullptr) - 1);
    if (((band.y2 - band.y1 + 1) & 1) != 0)
        return false;
    // What lies over the band, bottom first: labels are laid over the coffee from a picture kept while they stay the
    // same, anything else (the icon, the buttons) is drawn over it by LVGL into the band, as it stands this frame.
    std::vector<std::pair<lv_obj_t *, int>> layers; // a child, and its label picture's index, or -1
    size_t used = 0;
    const uint32_t n = lv_obj_get_child_cnt(_root);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *child = lv_obj_get_child(_root, i);
        if (child == _coffee || lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN))
            continue;
        lv_area_t c;
        lv_obj_get_coords(child, &c);
        const lv_coord_t ext = _lv_obj_get_ext_draw_size(child) + 1;
        if (c.y2 + ext < band.y1 || c.y1 - ext > band.y2)
            continue;
        if (lv_obj_check_type(child, &lv_label_class)) {
            if (used == _overlays.size())
                _overlays.emplace_back();
            if (overlay(child, _overlays[used])) {
                layers.push_back({child, static_cast<int>(used++)});
                continue;
            }
        }
        layers.push_back({child, -1});
    }
    const int width = lv_area_get_width(&band);
    const int height = lv_area_get_height(&band);
    if (_bandBuf.size() < static_cast<size_t>(width * height))
        _bandBuf.resize(static_cast<size_t>(width * height));
    auto drawByLvgl = [&](int x1, int x2) {
        lv_area_t part{static_cast<lv_coord_t>(std::max(x1, 0)), band.y1, static_cast<lv_coord_t>(std::min(x2, width - 1)),
                       band.y2};
        if (part.x1 <= part.x2)
            lv_obj_invalidate_area(_coffee, &part);
    };
    auto send = [&](int from, int to) { // [from, to]
        const int x1 = (from + 1) & ~1;
        const int x2 = ((to + 1) & ~1) - 1;
        if (x2 - x1 + 1 < 8)
            return false;
        lv_area_t part{static_cast<lv_coord_t>(x1), band.y1, static_cast<lv_coord_t>(x2), band.y2};
        lv_color_t *buf = _bandBuf.data();
        std::fill(buf, buf + lv_area_get_size(&part), lv_color_black());
        drawCoffee(buf, part, part);
        for (const auto &layer : layers) {
            if (layer.second >= 0)
                blendOverlay(_overlays[layer.second], buf, part);
            else
                drawChildInto(layer.first, buf, part);
        }
        driver->pushPixels({static_cast<int16_t>(x1), static_cast<int16_t>(band.y1), static_cast<int16_t>(x2 - x1 + 1),
                            static_cast<int16_t>(height)},
                           reinterpret_cast<const uint16_t *>(buf), static_cast<int16_t>(x2 - x1 + 1));
        // The odd column at either edge that the panel could not take is LVGL's to draw.
        if (from < x1)
            drawByLvgl(from, x1 - 1);
        if (x2 < to)
            drawByLvgl(x2 + 1, to);
        return true;
    };
    if (!send(0, width - 1))
        drawByLvgl(0, width - 1);
    return true;
#else
    (void)rows;
    return false;
#endif
}

void DrinksShot::drawFoam(int oldSurface) {
    // Two waves that travel opposite ways make the surface sway rather than scroll; the bubbles ride it.
    // Ten minutes around: a float of a long uptime in seconds would step coarser than a frame.
    const float t = (lv_tick_get() % 600000u) / 1000.0f;
    // A sine from a table: two thousand sinf calls a frame cost the device about a tenth of each second.
    constexpr int kSineSize = 1024;
    using SineTable = std::vector<float, PsramStlAllocator<float>>;
    static const SineTable sine = [] {
        SineTable table(kSineSize);
        for (int i = 0; i < kSineSize; i++)
            table[i] = std::sin(6.2831853f * i / kSineSize);
        return table;
    }();
    auto wave = [](float turns) { // sin(2 pi turns)
        return sine[static_cast<int>(std::floor(turns * kSineSize)) & (kSineSize - 1)];
    };
    auto surface = [&](float x) {
        return kFoamAmp * (0.65f * wave(x / 190.0f - t * 0.35f) + 0.35f * wave(x / 97.0f + t * 0.5f));
    };
    for (int x = 0; x < kSurfaceW; x++) {
        _wave[x] = static_cast<int16_t>(surface(static_cast<float>(x)) * 8.0f);
        _shine[x] = static_cast<int16_t>((surface(x + 23.0f) - 2.0f) * 8.0f);
    }
    for (int i = 0; i < kBubbles; i++) {
        const int d = 4 + (i * 3) % 4;
        const float speed = 9.0f + (i % 3) * 5.0f;
        const float x = std::fmod(i * 83.0f + t * speed, static_cast<float>(kWidth + 20)) - 10.0f;
        const int xi = std::min(std::max(static_cast<int>(x), 0), kSurfaceW - 1);
        _bubbles[i] = {static_cast<int16_t>(x), static_cast<int16_t>(_surfaceY + 1 + (i % 2) * 2 - _wave[xi] / 8),
                       static_cast<int16_t>(d)};
    }
    invalidateRows(std::min(oldSurface, _surfaceY) - kBandAbovePx, std::max(oldSurface, _surfaceY) + kBandBelowPx);
}

void DrinksShot::onFoamTimer(lv_timer_t *t) {
    auto *self = static_cast<DrinksShot *>(t->user_data);
    if (!self->_foamOn)
        return;
    const int old = self->_surfaceY;
    const int gap = self->_levelTarget - old;
    if (gap != 0) // a quarter of the way each frame, at least a pixel
        self->_surfaceY += gap > 0 ? std::max(1, gap / 4) : std::min(-1, gap / 4);
    self->drawFoam(old);
}

// Straight into LVGL's buffer, a pixel at a time: far cheaper than LVGL drawing two thick wavy lines and bubbles.
void DrinksShot::coffeeRow(int ly, int y, lv_color_t out[4]) {
    // The gradient in 16-bit colour would step in bands some 20 rows tall; an ordered dither spreads each step over
    // the rows around it. The pattern is tied to the screen's rows and columns, so it stands still as the coffee rises.
    static constexpr uint8_t kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const int64_t depth = ly < 0 ? 0 : std::min(ly, kHeight);
    auto channel = [&](int from, int to, int levels, uint8_t threshold) {
        // The exact value in levels of the panel's channel, in 1/16ths; the dither adds one where the rest is above
        // the threshold.
        const int64_t v16 = (from * (kHeight - depth) + to * depth) * levels * 16 / (kHeight * 255);
        return static_cast<uint8_t>(std::min<int64_t>(v16 / 16 + ((v16 % 16) > threshold ? 1 : 0), levels));
    };
    for (int k = 0; k < 4; k++) {
        const uint8_t t = kBayer[y & 3][k];
#if LV_COLOR_DEPTH == 16
        lv_color_t c;
        c.ch.red = channel(kCoffeeTopRgb >> 16, kCoffeeBottomRgb >> 16, 31, t);
        c.ch.green = channel((kCoffeeTopRgb >> 8) & 0xFF, (kCoffeeBottomRgb >> 8) & 0xFF, 63, t);
        c.ch.blue = channel(kCoffeeTopRgb & 0xFF, kCoffeeBottomRgb & 0xFF, 31, t);
        out[k] = c;
#else
        out[k] = lv_color_make(channel(kCoffeeTopRgb >> 16, kCoffeeBottomRgb >> 16, 255, t),
                               channel((kCoffeeTopRgb >> 8) & 0xFF, (kCoffeeBottomRgb >> 8) & 0xFF, 255, t),
                               channel(kCoffeeTopRgb & 0xFF, kCoffeeBottomRgb & 0xFF, 255, t));
#endif
    }
}

// The rows above this overlay are the screen's own, behind upstream's status bar: the coffee is drawn there on the
// screen, before its children, so that the bar's texts stay over it.
void DrinksShot::followScreen() {
    lv_obj_t *want = _view == View::Running || _view == View::Done ? lv_scr_act() : nullptr;
    if (want == _stripScreen)
        return;
    if (_stripScreen != nullptr) {
        lv_obj_remove_event_cb_with_user_data(_stripScreen, onDrawStrip, this);
        lv_obj_invalidate(_stripScreen);
    }
    _stripScreen = want;
    if (_stripScreen != nullptr)
        lv_obj_add_event_cb(_stripScreen, onDrawStrip, LV_EVENT_DRAW_MAIN, this);
}

void DrinksShot::invalidateStrip(int top) {
    if (_stripScreen == nullptr)
        return;
    lv_area_t a{0, static_cast<lv_coord_t>(std::max(kTop + top, 0)), kWidth - 1, kTop - 1};
    lv_obj_invalidate_area(_stripScreen, &a);
}

void DrinksShot::onDrawStrip(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    if (self->_surfaceY >= 0 || self->_tinted != nullptr)
        return; // not up there yet, or full: the screen's colour is the coffee's then
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    const lv_area_t strip{0, static_cast<lv_coord_t>(kTop + self->_surfaceY), kWidth - 1, kTop - 1};
    lv_area_t clip;
    if (!_lv_area_intersect(&clip, ctx->clip_area, &strip))
        return;
    auto *buf = static_cast<lv_color_t *>(ctx->buf);
    const lv_area_t &ba = *ctx->buf_area;
    const int stride = lv_area_get_width(&ba);
    for (int y = clip.y1; y <= clip.y2; y++) {
        lv_color_t pattern[4];
        coffeeRow(0, y, pattern); // the coffee's top colour, as on the rows just under the bar
        // A flat crema over it: the wave and its shine are the overlay's, and this strip is only 26 px.
        const bool crema = y - strip.y1 < kCremaPx;
        lv_color_t *row = buf + (y - ba.y1) * stride - ba.x1;
        for (int x = clip.x1; x <= clip.x2; x++)
            row[x] = crema ? kCrema : pattern[x & 3];
    }
}

void DrinksShot::onDrawCoffee(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_area_t coords;
    lv_obj_get_coords(self->_coffee, &coords);
    lv_area_t clip;
    if (_lv_area_intersect(&clip, ctx->clip_area, &coords))
        self->drawCoffee(static_cast<lv_color_t *>(ctx->buf), *ctx->buf_area, clip);
}

void DrinksShot::drawCoffee(lv_color_t *buf, const lv_area_t &bufArea, const lv_area_t &clip) const {
    // Over what is already in buf (the black behind the coffee): LVGL's frame, or the band sent to the panel.
    lv_area_t coords;
    lv_obj_get_coords(_coffee, &coords);
    const lv_area_t *ba = &bufArea;
    const int stride = lv_area_get_width(ba);
    const DrinksShot *self = this;
    const int level = self->_surfaceY;
    const bool foam = self->_foamOn;
    const int firstRow = foam ? level - kFoamAmp - 4 : level;
    for (int y = std::max<int>(clip.y1, coords.y1 + firstRow); y <= clip.y2; y++) {
        const int ly = y - coords.y1;
        lv_color_t pattern[4]; // the row's coffee, dithered: it repeats every four pixels
        coffeeRow(ly, y, pattern);
        lv_color_t *row = buf + (y - ba->y1) * stride - ba->x1;
        const int ly8 = ly * 8;
        // Under the crema's deepest point, the row is plain coffee.
        const bool plain = !foam || ly > level + kFoamAmp + kCremaPx + 6;
        if (plain) {
            for (int x = clip.x1; x <= clip.x2; x++)
                row[x] = pattern[x & 3];
            continue;
        }
        lv_color_t fade[4][33]; // crema into this row's coffee, in eighths of a pixel under the crema
        for (int k = 0; k < 4; k++) {
            for (int i = 0; i <= 32; i++)
                fade[k][i] = lv_color_mix(pattern[k], kCrema, static_cast<lv_opa_t>(i * 255 / 32));
        }
        for (int x = clip.x1; x <= clip.x2; x++) {
            const int lx = std::min(std::max(x - coords.x1, 0), kSurfaceW - 1);
            const int top8 = level * 8 - self->_wave[lx]; // the surface, in eighths of a pixel
            const int below8 = ly8 + 8 - top8;            // how far this pixel's bottom is under it
            if (below8 <= 0)
                continue;
            lv_color_t c = fade[x & 3][std::min(std::max(below8 - kCremaPx * 8, 0), 32)];
            const int shine8 = level * 8 - self->_shine[lx];
            const int fromShine = std::abs(ly8 + 4 - shine8);
            if (fromShine < 12)
                c = lv_color_mix(c, kCremaLight, static_cast<lv_opa_t>(fromShine * 255 / 12));
            row[x] = below8 >= 8 ? c : lv_color_mix(c, row[x], static_cast<lv_opa_t>(below8 * 32 - 1)); // the edge, smoothed
        }
    }
    if (!foam)
        return;
    for (const Bubble &b : self->_bubbles) {
        const int r = b.d / 2;
        for (int y = std::max<int>(clip.y1, coords.y1 + b.y - r); y <= std::min<int>(clip.y2, coords.y1 + b.y + r); y++) {
            lv_color_t *row = buf + (y - ba->y1) * stride - ba->x1;
            const int dy = y - coords.y1 - b.y;
            for (int x = std::max<int>(clip.x1, coords.x1 + b.x - r); x <= std::min<int>(clip.x2, coords.x1 + b.x + r); x++) {
                const int dx = x - coords.x1 - b.x;
                if (dx * dx + dy * dy <= r * r)
                    row[x] = lv_color_mix(kCremaLight, row[x], 210);
            }
        }
    }
}

void DrinksShot::startRun(const std::string &name, const std::string &profile, const lv_img_dsc_t *icon) {
    _trace.start();
    _weight = 0.0f;
    _elapsedMs = 0;
    lv_img_set_src(_icon, icon);
    lv_obj_update_layout(_icon);
    centreAt(_icon, kColumnX[0], kButtonY);
    setCaption(name, profile);
    show(View::Running);
}

void DrinksShot::startGrind() {
    drinks::Drink drink;
    DrinkStore *store = _controller->getDrinkStore();
    if (store != nullptr && store->selected(drink)) {
        fill(drink);
        _drinkId = drink.id;
    }
    setFill(0.0f);
    lv_label_set_text(_number, "");
    lv_label_set_text(_tenths, "");
    lv_label_set_text(_unit, "");
    lv_label_set_text(_sub, "");
    setCaptionText(""); // the pill under Stop says it
    show(View::Grinding);
}

void DrinksShot::updateGrind(bool byWeight, float grams, uint32_t elapsedMs, float target) {
    // Only the weight, or the time when nothing weighs the grind: no coffee, nothing moves.
    char buf[32];
    const float value = byWeight ? std::max(grams, 0.0f) : elapsedMs / 1000.0f;
    const long tenths = std::lround(value * 10.0f);
    std::snprintf(buf, sizeof(buf), "%ld.", tenths / 10);
    bool moved = setText(_number, buf);
    std::snprintf(buf, sizeof(buf), "%ld", tenths % 10);
    setText(_tenths, buf);
    if (target > 0.0f)
        std::snprintf(buf, sizeof(buf), "/ %.0f %s", target, byWeight ? "g" : "s");
    else
        std::snprintf(buf, sizeof(buf), "%s", byWeight ? "g" : "s");
    moved = setText(_unit, buf) || moved;
    if (moved) {
        lv_obj_update_layout(_root);
        placeNumber();
    }
    _badge.show("Grinding", activity::grinding(), target > 0.0f ? value / target : -1.0f);
}

void DrinksShot::fill(const drinks::Drink &drink) {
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
    setCaption(drink.name, profile);

    char buf[32];
    if (target > 0.0f) {
        std::snprintf(buf, sizeof(buf), "%.0f", target);
        lv_label_set_text(_number, buf);
        lv_label_set_text(_unit, "g");
    } else {
        lv_label_set_text(_number, "");
        lv_label_set_text(_unit, "");
    }
    lv_label_set_text(_tenths, "");
    std::snprintf(buf, sizeof(buf),
                  "%d \xC2\xB0"
                  "C",
                  wholeDegrees(_controller->getTargetTemp()));
    lv_obj_set_style_text_font(_sub, &drinks_font_value_28, 0); // the target, as big as the home shows it
    lv_obj_set_style_text_color(_sub, kCream, 0);
    _hotShown = false; // showBoiler() puts the boiler back if it is too hot
    lv_label_set_text(_sub, buf);
    lv_obj_update_layout(_root);
    placeNumber();
    centreAt(_sub, kWidth / 2, kSubY - 6);
    setFill(0.0f);
    setStartLabel(_controller->drinkGrindsNow());
}

std::string DrinksShot::keyOf(const drinks::Drink &drink) const {
    Profile &p = _controller->getProfileManager()->getSelectedProfile();
    const float target = p.isVolumetric() && _controller->isVolumetricAvailable() ? p.getTotalVolume() : 0.0f;
    char buf[48];
    std::snprintf(buf, sizeof(buf), "|%d|%.0f|%d|", static_cast<int>(drink.icon), target,
                  wholeDegrees(_controller->getTargetTemp()));
    const guard_view::GuardView boiler = guard_view::guardView(_controller);
    const int hot = boiler.tooHot ? _ui->barDegrees() : 0; // as showBoiler() draws it
    return drink.id + "|" + drink.name + "|" + p.label.c_str() + buf + (_controller->drinkGrindsNow() ? "g" : "b") +
           std::to_string(hot) + "|" + std::to_string(static_cast<int>(boiler.cooling)) + "|" +
           std::to_string(wholeDegrees(boiler.limit)) + (group_view::groupView(_controller).held ? "h" : ""); // Start is dimmed
}

void DrinksShot::prepare(const drinks::Drink &drink) {
#if defined(GM_DRIVER_PULLS_SHEET)
    if (_view != View::Hidden)
        return;
    if (keyOf(drink) == _preparedKey)
        return;
    Driver *driver = _ui->getPanelDriver();
    if (driver == nullptr || !driver->canSlideSheet() || !slideBuffers())
        return;
    // Hidden, so nothing of this reaches the panel; a snapshot draws its object all the same.
    fill(drink);
    setChildren(View::Ready);
    takeSheet(drink);
#else
    (void)drink;
#endif
}

bool DrinksShot::takeSheet(const drinks::Drink &drink) {
#if defined(GM_DRIVER_PULLS_SHEET)
    _preparedKey.clear();
    lv_img_dsc_t dsc;
    lv_obj_update_layout(_root);
    if (lv_snapshot_take_to_buf(_root, LV_IMG_CF_TRUE_COLOR, &dsc, _slideSheet, _slideBytes) != LV_RES_OK ||
        dsc.header.w != kWidth)
        return false;
    _preparedKey = keyOf(drink);
    return true;
#else
    (void)drink;
    return false;
#endif
}

void DrinksShot::open(const drinks::Drink &drink, lv_obj_t *under) {
    fill(drink);
    _readyAtMs = lv_tick_get();
    _drinkId = drink.id;
    _backAfterCooling = false;
    _under = under;
    if (!slideIn(drink)) // down over the drinks, by itself
        show(View::Ready);
    // From the slide's end: LVGL sees no touch while it slides, so a second tap reaches it only after it.
    _openedAtMs = lv_tick_get();
}

void DrinksShot::placeNumber() {
    // With tenths, the decimal point stays put and the whole grams grow to the left: a new gram redraws only its
    // own label, not the number and the unit around it. That centres a weight of two digits, the most common one.
    // Without, the number and its unit are centred together.
    const int numberW = lv_obj_get_width(_number);
    const int tenthsW = lv_label_get_text(_tenths)[0] != '\0' ? lv_obj_get_width(_tenths) : 0;
    const int unitW = lv_obj_get_width(_unit);
    const int left = tenthsW > 0 ? kTenthsX + 3 - numberW : kWidth / 2 - (numberW + 6 + unitW) / 2;
    centreAt(_number, left + numberW / 2, kNumberY);
    lv_obj_align_to(_tenths, _number, LV_ALIGN_OUT_RIGHT_TOP, -3, 0);
    lv_obj_align_to(_unit, tenthsW > 0 ? _tenths : _number, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -16);
}

void DrinksShot::updateRunning() {
    // Only what changed: each redraw over the coffee costs the wave frames.
    char buf[32];
    const long tenths = std::lround(std::max(_weight, 0.0f) * 10.0f);
    std::snprintf(buf, sizeof(buf), "%ld.", tenths / 10);
    bool moved = setText(_number, buf);
    std::snprintf(buf, sizeof(buf), "%ld", tenths % 10);
    setText(_tenths, buf);
    if (_targetWeight > 0.0f)
        std::snprintf(buf, sizeof(buf), "/ %.0f g", _targetWeight);
    else
        std::snprintf(buf, sizeof(buf), "g");
    moved = setText(_unit, buf) || moved;
    std::snprintf(buf, sizeof(buf), "%lu s", static_cast<unsigned long>(_elapsedMs / 1000));
    if (lv_obj_get_style_text_font(_sub, LV_PART_MAIN) != &drinks_font_value_28) {
        lv_obj_set_style_text_font(_sub, &drinks_font_value_28, 0);
        lv_label_set_text(_sub, "");
    }
    const bool subMoved = setText(_sub, buf);
    if (moved || subMoved) {
        lv_obj_update_layout(_root);
        if (moved) {
            placeNumber();
        }
        if (subMoved)
            centreAt(_sub, kWidth / 2, kSubY - 6);
    }
    // No pressure while it brews (Petr, 2026-12-24): the caption keeps the profile, for what the shot does.
    const float f = shot_trace::fill(_weight, _targetWeight, _elapsedMs / 1000.0f, _totalS);
    setFill(f, _view == View::Running);
    if (_view == View::Running)
        _badge.show("Brewing", activity::brewing(), _targetWeight > 0.0f || _totalS > 0.0f ? f : -1.0f);
}

void DrinksShot::updateDone(uint32_t now) {
    // The offer can follow the summary by a pass (the shot's end is handled on the logic task), and goes once taken.
    if (DrinksPlugin::instance().steamOffered() != _steamShown)
        setChildren(View::Done);
    (void)now; // the summary goes home by itself after kDoneShownMs, with no countdown (Petr, 2026-12-24)
}

void DrinksShot::loop() {
    if (_root == nullptr)
        return;
    const uint32_t now = lv_tick_get();
    if (_leavingSinceMs != 0 && ((_homeShown && _homeShown()) || now - _leavingSinceMs > kLeaveMs))
        show(View::Hidden);
    tintStatusBar(); // the screen under the summary can change while it shows
    followScreen();
    if (now - _lastUpdateMs < kUpdateMs && !_ui->barDegreesChanged())
        return;
    updateGroupHint(_view);
    _lastUpdateMs = now;

    std::string startName, startProfile;
    const lv_img_dsc_t *startIcon = nullptr;
    bool running = false;
    bool toolRuns = false;
    bool grinding = false, grindByWeight = false;
    float grindGrams = 0.0f, grindTarget = 0.0f;
    uint32_t grindElapsedMs = 0;
    {
        // The logic, AsyncTCP and BLE tasks replace the process at any time; hold the lock across every read.
        std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
        // A stopped brew moves to the last process and may still call itself active; only the current one runs.
        Process *current = _controller->getProcess();
        Process *process = current != nullptr || !_trackedRun ? current : _controller->getLastProcess();
        auto *bp = process != nullptr && process->getType() == MODE_BREW ? static_cast<BrewProcess *>(process) : nullptr;
        // A pump tool's run (#645) shows with the cleaning programs, though a calibration's is no utility profile.
        const bool brews = bp != nullptr && process == current && bp->isActive();
        toolRuns = brews && tool_run::isToolProfile(bp->profile.id.c_str());
        running = brews && !bp->profile.utility && !toolRuns;
        // A drink that grinds first (#424) grinds in brew mode; its grind shows here, upstream's grind screen does not.
        if (current != nullptr && current->getType() == MODE_GRIND && current->isActive() &&
            _controller->getMode() == MODE_BREW) {
            auto *gp = static_cast<GrindProcess *>(current);
            grinding = true;
            grindByWeight = gp->target == ProcessTarget::VOLUMETRIC;
            grindGrams = static_cast<float>(gp->currentVolume);
            grindElapsedMs = ::millis() - gp->started;
            grindTarget = grindByWeight ? static_cast<float>(gp->grindVolume) : gp->time / 1000.0f;
        }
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

    if (grinding) {
        if (_view != View::Grinding)
            startGrind();
        updateGrind(grindByWeight, grindGrams, grindElapsedMs, grindTarget);
        return;
    }
    if (_view == View::Grinding) {
        // Ground: Start is back, and the next press brews.
        drinks::Drink drink;
        DrinkStore *store = _controller->getDrinkStore();
        if (store != nullptr && store->selected(drink))
            fill(drink);
        _readyAtMs = now;
        show(View::Ready);
        return;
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
            std::snprintf(buf, sizeof(buf), "%lu s \xC2\xB7 1:%.1f", static_cast<unsigned long>(_elapsedMs / 1000), ratio);
        else
            std::snprintf(buf, sizeof(buf), "%lu s", static_cast<unsigned long>(_elapsedMs / 1000));
        lv_obj_set_style_text_font(_sub, &drinks_font_text_24, 0); // the summary has words
        lv_label_set_text(_sub, buf);
        lv_label_set_text(_unit, "g");
        setCaptionText(_profileName.c_str());
        lv_obj_update_layout(_root);
        placeNumber();
        centreAt(_sub, kWidth / 2, kSubY - 6);
        _doneAtMs = now;
        show(View::Done);
        // The cup full to the top, drawn whole by LVGL: the last pushes covered only the band around the moving level.
        lv_obj_invalidate(_coffee);
    }
    // A steam drink switches to steam as its shot ends; its summary stays. A pump tool's run has its Stop on the screen below.
    const int mode = _controller->getMode();
    if (_view != View::Hidden && (toolRuns || (mode != MODE_BREW && mode != MODE_STEAM) || _controller->isErrorState())) {
        show(View::Hidden);
        return;
    }
    // Another process (the boiler's cooling, #470) shows on its own screen.
    if ((_view == View::Ready || _view == View::Plan) &&
        (mode != MODE_BREW || _ui->isBrewConfirmVisible() || _controller->isActive() || now - _readyAtMs >= kReadyShownMs)) {
        _backAfterCooling = guard_view::guardView(_controller).cooling == guard_view::GuardView::Cooling::Running;
        show(View::Hidden);
        return;
    }
    if (_backAfterCooling && (_view != View::Hidden || mode != MODE_BREW)) {
        _backAfterCooling = false; // something else came since
    } else if (_backAfterCooling && !_controller->isActive() && _homeShown && _homeShown()) {
        // Where Cool was tapped, under the note on how the cooling ended.
        _backAfterCooling = false;
        _readyAtMs = _openedAtMs = now;
        lv_obj_t *over = lv_obj_get_child(lv_layer_top(), -1);
        show(View::Ready);
        if (over != _root) // the note, on top before
            lv_obj_move_foreground(over);
    }
    if (_view == View::Ready && _controller->drinkGrindsNow() != _startGrinds)
        setStartLabel(!_startGrinds); // after the grind: the next press brews
    if (_view == View::Done && _leavingSinceMs == 0) {
        if (now - _doneAtMs >= (mode == MODE_STEAM ? kDoneBeforeSteamMs : kDoneShownMs))
            goHome();
        else
            updateDone(now);
    }
}

void DrinksShot::onRootClicked(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    if (lv_event_get_code(e) == LV_EVENT_GESTURE) {
        if (lv_indev_get_gesture_dir(lv_indev_get_act()) != LV_DIR_TOP)
            return;
        if (self->_view == View::Plan) {
            lv_indev_wait_release(lv_indev_get_act());
            self->show(View::Ready); // up closes the profile's graph first
            return;
        }
        if (self->_view != View::Ready && self->_view != View::Done)
            return; // elsewhere the swipe means nothing, so it must not swallow a press on Stop or Back
        if (self->pullOut())
            return;                                // the finger took it up, or let it back down
        lv_indev_wait_release(lv_indev_get_act()); // no click on what the swipe started on
    } else if (self->_view == View::Running && self->releasedOnStart()) {
        self->_controller->deactivate(); // lifted on Stop, however long it was held: its press was reported elsewhere
        return;
    } else if (self->_view == View::Ready) {
        if (lv_tick_get() - self->_openedAtMs < kOpenGraceMs)
            return; // the tap that opened it, tapped again
        if (!self->releasedOnStart())
            self->show(View::Plan); // a tap shows what the profile will do; only a swipe up leaves
        else if (!restedTouch())
            self->start(); // a tap that lifted on Start is Start, wherever its press was reported
        return;
    }
    self->leave();
}

void DrinksShot::leave() {
    if (_view == View::Done)
        goHome();
    else if (_view == View::Ready)
        show(View::Hidden); // back to the drinks
}

void DrinksShot::setCaption(const std::string &name, const std::string &profile) {
    _drinkName = name;
    _profileName = profile;
    // Up to three lines, as on the home; a longer name ends in an ellipsis.
    lv_label_set_long_mode(_name, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(_name, kNameW);
    lv_obj_set_height(_name, LV_SIZE_CONTENT);
    lv_label_set_text(_name, name.c_str());
    lv_obj_update_layout(_name);
    const lv_coord_t threeLines = 3 * lv_font_get_line_height(&drinks_font_text_21);
    if (lv_obj_get_height(_name) > threeLines) {
        lv_label_set_long_mode(_name, LV_LABEL_LONG_DOT);
        lv_obj_set_height(_name, threeLines);
        lv_obj_update_layout(_name);
    }
    // Its first line where a single one sits; a second goes below.
    lv_obj_set_pos(_name, kColumnX[0] - kNameW / 2, kNameY - lv_font_get_line_height(&drinks_font_text_21) / 2);
    setCaptionText(profile.c_str());
}

void DrinksShot::setStartLabel(bool grind) {
    // What the press does: a drink that grinds first grinds, and the press after it brews.
    _startGrinds = grind;
    lv_label_set_text(_startLabel, _startCools ? "Cool" : grind ? "Grind" : "Brew");
    lv_obj_update_layout(_startLabel);
    centreAt(_startLabel, kColumnX[3], kNameY);
}

void DrinksShot::setCaptionText(const char *text) {
    // The big font where the line fits, else the next one down: cut short only when even that is too long.
    lv_point_t size;
    lv_txt_get_size(&size, text, &drinks_font_text_24, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const lv_font_t *font = size.x <= kCaptionW ? &drinks_font_text_24 : &drinks_font_text_20;
    if (lv_obj_get_style_text_font(_caption, 0) != font)
        lv_obj_set_style_text_font(_caption, font, 0);
    lv_label_set_text(_caption, text);
    lv_obj_update_layout(_caption);
    centreAt(_caption, kWidth / 2, kCaptionY);
}

bool DrinksShot::slideBuffers() {
    const uint32_t bytes = lv_snapshot_buf_size_needed(_root, LV_IMG_CF_TRUE_COLOR);
    if (_slideBytes < bytes) {
        lv_mem_free(_slideUnder);
        lv_mem_free(_slideSheet);
        _slideUnder = lv_mem_alloc(bytes); // in PSRAM on the device
        _slideSheet = lv_mem_alloc(bytes);
        _slideBytes = _slideUnder != nullptr && _slideSheet != nullptr ? bytes : 0;
        _preparedKey.clear();
        _underVersion = 0;
    }
    return _slideBytes > 0;
}

const uint16_t *DrinksShot::drinksUnder(bool shown) {
#if defined(GM_DRIVER_PULLS_SHEET)
    // A picture costs about a tenth of a second on the module, so one that is still right is used again.
    if (_under == nullptr || !slideBuffers())
        return nullptr;
    const DrinksPicture drinks = _underPicture ? _underPicture(_slideBytes) : DrinksPicture{};
    if (drinks.pixels != nullptr)
        return static_cast<const uint16_t *>(drinks.pixels);
    if (drinks.version == 0 || drinks.version != _underVersion) {
        _underVersion = 0;
        const lv_disp_drv_t *drv = lv_disp_get_default()->driver;
        lv_img_dsc_t dsc;
        if (shown && drv->direct_mode && drv->hor_res == kWidth) {
            // LVGL's one buffer holds the whole screen: copied from there, the picture need not be drawn.
            lv_refr_now(nullptr);
            std::memcpy(_slideUnder, static_cast<const lv_color_t *>(drv->draw_buf->buf1) + kTop * kWidth,
                        sizeof(lv_color_t) * kWidth * kHeight);
        } else if (lv_snapshot_take_to_buf(_under, LV_IMG_CF_TRUE_COLOR, &dsc, _slideUnder, _slideBytes) != LV_RES_OK ||
                   dsc.header.w != kWidth)
            return nullptr;
        _underVersion = drinks.version;
    }
    return static_cast<const uint16_t *>(_slideUnder);
#else
    (void)shown;
    return nullptr;
#endif
}

bool DrinksShot::slideIn(const drinks::Drink &drink) {
#ifdef GM_DRIVER_PULLS_SHEET
    Driver *driver = _ui->getPanelDriver();
    if (driver == nullptr || !driver->canSlideSheet())
        return false;
    SheetPull slide;
    slide.under = drinksUnder(true);
    if (slide.under == nullptr)
        return false;
    if (keyOf(drink) != _preparedKey) {
        setChildren(View::Ready);
        if (!takeSheet(drink))
            return false;
    }
    slide.sheet = static_cast<const uint16_t *>(_slideSheet);
    slide.stride = static_cast<int16_t>(kWidth);
    slide.area = {0, static_cast<int16_t>(kTop), static_cast<int16_t>(kWidth), static_cast<int16_t>(kHeight)};
    slide.opening = true;
    driver->slideSheet(slide);      // returns once it has settled
    lv_disp_trig_activity(nullptr); // no picture is taken before the next swipe has had its chance
    withoutRedraw([this] { show(View::Ready); });
    return true;
#else
    (void)drink;
    return false;
#endif
}

bool DrinksShot::pullOut() {
#ifdef GM_DRIVER_PULLS_SHEET
    Driver *driver = _ui->getPanelDriver();
    lv_indev_t *indev = lv_indev_get_act();
    if (indev == nullptr || driver == nullptr || !driver->canPullSheet())
        return false;
    SheetPull pull; // no picture of this screen: the driver moves what shows, so the finger need not wait for one
    pull.under = drinksUnder(false);
    if (pull.under == nullptr)
        return false;
    pull.stride = static_cast<int16_t>(kWidth);
    pull.area = {0, static_cast<int16_t>(kTop), static_cast<int16_t>(kWidth), static_cast<int16_t>(kHeight)};
    pull.opening = false;
    const bool open = driver->pullSheet(pull); // returns once the finger has lifted and it has settled
    lv_indev_wait_release(indev);
    lv_indev_reset(indev, nullptr);
    lv_disp_trig_activity(nullptr); // LVGL saw no touch meanwhile: no picture is taken before the next swipe has had its chance
    if (open)
        return true;
    if (_view == View::Ready && _homeShown && _homeShown())
        withoutRedraw([this] { leave(); });
    else
        leave(); // the drinks are not up: a summary waits for them, or another screen has come under the brew screen
    return true;
#else
    return false;
#endif
}

void DrinksShot::onStop(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    if (lv_event_get_code(e) != LV_EVENT_PRESSED) {
        self->_stopHeld = false;
        return;
    }
    self->_stopHeld = true;
    self->_controller->deactivate();
}

void DrinksShot::onTrack(lv_event_t *e) {
    // The touch chip can report a tap's first point where the last tap ended. LVGL sends PRESSED and a first PRESSING
    // with that same point: the movement counts from the first point that differs from it.
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    lv_indev_t *indev = lv_indev_get_act();
    if (indev == nullptr)
        return;
    lv_point_t at;
    lv_indev_get_point(indev, &at);
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        self->_touchPress = at;
        self->_touchOriginSet = false;
        self->_touchMoved = false;
        return;
    }
    if (!self->_touchOriginSet) {
        if (at.x == self->_touchPress.x && at.y == self->_touchPress.y)
            return;
        self->_touchOrigin = at;
        self->_touchOriginSet = true;
        return;
    }
    if (std::abs(at.x - self->_touchOrigin.x) > kTapSlopPx || std::abs(at.y - self->_touchOrigin.y) > kTapSlopPx)
        self->_touchMoved = true;
}

bool DrinksShot::releasedOnStart() const {
    // A tap, not a swipe, that lifted on Start: where it lifted decides, since its first point may be stale. The area
    // is generous, the whole last column from above the button down to its label. The release of the press that
    // stopped the shot or the grind never counts.
    lv_indev_t *indev = lv_indev_get_act();
    // A touch read only once (a splash, a cloth) is no tap; the wide display's driver drops it, by reading every touch
    // a second time.
    if (indev == nullptr || _touchMoved || _stopHeld)
        return false;
    lv_point_t at;
    lv_indev_get_point(indev, &at);
    if (_touchOriginSet && (std::abs(at.x - _touchOrigin.x) > kTapSlopPx || std::abs(at.y - _touchOrigin.y) > kTapSlopPx))
        return false;
    return at.x >= kColumnX[3] - kButtonD / 2 - 24 && at.y >= kTop + kButtonY - kButtonD / 2 - 24 && at.y <= kTop + kNameY + 20;
}

void DrinksShot::onStart(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    if (self->_view == View::Ready && lv_tick_get() - self->_openedAtMs < kOpenGraceMs) {
        self->_stopHeld = false;
        return;
    }
    if (self->releasedOnStart() && !restedTouch())
        self->start();
    self->_stopHeld = false;
}

void DrinksShot::start() {
    // Applied again: the profile may have been changed elsewhere while the screen was open.
    if (!_controller->selectDrink(_drinkId)) {
        show(View::Hidden);
        return;
    }
    const guard_view::GuardView boiler = guard_view::guardView(_controller);
    // Start cools the boiler where it can, after a question. This comes before the warm-up's hold, which can outlast its
    // boost when steam heated the boiler meanwhile.
    if (boiler.cooling == guard_view::GuardView::Cooling::Possible) {
        DrinksPlugin::instance().askCooling();
        return;
    }
    if (boiler.tooHot)
        return; // held until the boiler falls to the limit
    if (group_view::groupView(_controller).held)
        return; // the boost or its coast: the warm-up holds the shot, and the status bar says why
    if (DrinksPlugin::instance().askBeforeBrew())
        return;              // the group still warms: DrinksAsk asks, and its Brew now brews
    _controller->activate(); // the next loop() sees the brew and runs the shot from here
}

void DrinksShot::onSteam(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    // As Graph: the press that stopped the shot, still down where Steam now is, takes nothing.
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        self->_graphFromStop = self->_stopHeld;
        return;
    }
    if (self->_graphFromStop) {
        self->_graphFromStop = false;
        self->_stopHeld = false;
        return;
    }
    if (restedTouch())
        return;
    DrinksPlugin::instance().steamNow(); // the summary stays; the steam screen follows it
}

void DrinksShot::onGraph(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    // The finger that stopped the shot may still be down where Graph now is: that press opens nothing.
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        self->_graphFromStop = self->_stopHeld;
        return;
    }
    if (self->_graphFromStop) {
        self->_graphFromStop = false;
        self->_stopHeld = false;
        return;
    }
    self->show(View::Graph);
}

#endif // GM_DRINKS
