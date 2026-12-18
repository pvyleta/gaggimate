#include "DrinksShot.h"

#include "DrinksAssets.h"
#include "DrinksWidgets.h"

#include <algorithm>
#include <cstdio>
#include <display/core/Controller.h>
#include <display/core/constants.h>
#include <display/core/process/BrewProcess.h>
#include <display/ui/default/DefaultUI.h>
#include <display/ui/default/eez/eez-flow.h>

namespace {

using namespace drinks_ui;

constexpr uint32_t kUpdateMs = 250;
constexpr uint32_t kDoneShownMs = 10000;
constexpr uint32_t kLearnGraceMs = 500; // five of the logic task's passes
constexpr int kNameY = 162 - kTop;
constexpr int kSubY = 180 - kTop;
constexpr int kNumberY = 92 - kTop;
constexpr int kCremaH = 4;

const lv_color_t kCream = cream();
const lv_color_t kCoffeeTop = lv_color_hex(0x6B4423);
const lv_color_t kCoffeeBottom = lv_color_hex(0x24120A);
const lv_color_t kCrema = lv_color_hex(0xC8955A);
const lv_color_t kStopRed = lv_color_hex(0xC0392B);
const lv_color_t kMuted = lv_color_hex(0xB8AFA4);
const lv_color_t kPressure = lv_color_hex(0x5B9BFF);
const lv_color_t kFlow = lv_color_hex(0x3CC8B4);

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

    _coffee = plain(_root);
    lv_obj_clear_flag(_coffee, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_width(_coffee, kWidth);
    lv_obj_set_style_bg_opa(_coffee, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(_coffee, kCoffeeTop, 0);
    lv_obj_set_style_bg_grad_color(_coffee, kCoffeeBottom, 0);
    lv_obj_set_style_bg_grad_dir(_coffee, LV_GRAD_DIR_VER, 0);
    _crema = plain(_root);
    lv_obj_clear_flag(_crema, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(_crema, kWidth, kCremaH);
    lv_obj_set_style_bg_opa(_crema, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(_crema, kCrema, 0);

    // Left: the drink, where the home shows its first column.
    _icon = lv_img_create(_root);
    lv_obj_set_style_img_recolor(_icon, kCream, 0);
    lv_obj_set_style_img_recolor_opa(_icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(_icon, LV_OBJ_FLAG_EVENT_BUBBLE);
    _name = label(_root, &drinks_font_text_16, kCream);
    _profile = label(_root, &drinks_font_text_14, kMuted);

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

    buildGraph();
    show(View::Hidden);
}

void DrinksShot::buildGraph() {
    _graph = plain(_root);
    lv_obj_set_size(_graph, kWidth, kHeight);
    lv_obj_set_style_bg_color(_graph, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(_graph, LV_OPA_COVER, 0);
    lv_obj_add_flag(_graph, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_graph, LV_OBJ_FLAG_EVENT_BUBBLE);

    lv_obj_t *back = plain(_graph);
    lv_obj_set_size(back, 80, 32);
    lv_obj_set_pos(back, 4, 0);
    lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(back, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(back, onBack, LV_EVENT_CLICKED, this);
    lv_obj_t *backText = label(back, &lv_font_montserrat_16, kCream);
    lv_label_set_text(backText, LV_SYMBOL_LEFT " Back");
    lv_obj_align(backText, LV_ALIGN_LEFT_MID, 8, 0);

    _graphTitle = label(_graph, &drinks_font_text_14, kCream);
    lv_obj_set_pos(_graphTitle, 92, 8);

    struct Key {
        const char *text;
        lv_color_t color;
    };
    const Key keys[] = {{"bar", kPressure}, {"ml/s", kFlow}, {"g", kCream}};
    int x = kWidth - 12;
    for (int i = 2; i >= 0; i--) {
        lv_obj_t *k = label(_graph, &drinks_font_text_14, keys[i].color);
        lv_label_set_text(k, keys[i].text);
        lv_obj_update_layout(k);
        x -= lv_obj_get_width(k);
        lv_obj_set_pos(k, x, 8);
        x -= 14;
    }

    _chart = lv_chart_create(_graph);
    lv_obj_set_size(_chart, kWidth - 24, kHeight - 44);
    lv_obj_set_pos(_chart, 12, 36);
    lv_obj_set_style_bg_opa(_chart, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(_chart, 0, 0);
    lv_obj_set_style_pad_all(_chart, 0, 0);
    lv_obj_set_style_line_color(_chart, lv_color_hex(0x2A2A2A), LV_PART_MAIN);
    lv_obj_set_style_line_width(_chart, 2, LV_PART_ITEMS);
    lv_obj_set_style_size(_chart, 0, LV_PART_INDICATOR); // no dots on the points
    lv_chart_set_type(_chart, LV_CHART_TYPE_LINE);
    lv_chart_set_div_line_count(_chart, 4, 0);
    lv_chart_set_update_mode(_chart, LV_CHART_UPDATE_MODE_SHIFT);
    // Pressure and flow share the left scale in tenths (0-12); the weight has the right one.
    lv_chart_set_range(_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 120);
    _pressureSeries = lv_chart_add_series(_chart, kPressure, LV_CHART_AXIS_PRIMARY_Y);
    _flowSeries = lv_chart_add_series(_chart, kFlow, LV_CHART_AXIS_PRIMARY_Y);
    _weightSeries = lv_chart_add_series(_chart, kCream, LV_CHART_AXIS_SECONDARY_Y);
}

void DrinksShot::show(View view) {
    _view = view;
    if (view == View::Hidden) {
        lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(_root);
    const bool running = view == View::Running;
    const bool done = view == View::Done;
    if (running) {
        lv_obj_clear_flag(_stop, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(_stop, LV_OBJ_FLAG_HIDDEN);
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
        fillGraph();
        lv_obj_clear_flag(_graph, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(_graph, LV_OBJ_FLAG_HIDDEN);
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
    lv_obj_set_height(_coffee, h);
    lv_obj_set_y(_coffee, kHeight - h);
    lv_obj_set_y(_crema, kHeight - h - kCremaH / 2);
    if (h > 0) {
        lv_obj_clear_flag(_crema, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(_crema, LV_OBJ_FLAG_HIDDEN);
    }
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
    centreAt(_name, kColumnX[0], kNameY);
    centreAt(_profile, kColumnX[0], kSubY);
    show(View::Running);
}

void DrinksShot::updateRunning() {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", _weight);
    lv_label_set_text(_number, buf);
    if (_targetWeight > 0.0f)
        std::snprintf(buf, sizeof(buf), "/ %.0f g", _targetWeight);
    else
        std::snprintf(buf, sizeof(buf), "g");
    lv_label_set_text(_unit, buf);
    std::snprintf(buf, sizeof(buf), "%lu s", static_cast<unsigned long>(_elapsedMs / 1000));
    lv_label_set_text(_sub, buf);
    lv_obj_update_layout(_root);
    centreAt(_number, kWidth / 2 - lv_obj_get_width(_unit) / 2 - 3, kNumberY);
    lv_obj_align_to(_unit, _number, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -16);
    centreAt(_sub, kWidth / 2, kSubY - 6);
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

void DrinksShot::fillGraph() {
    const auto &samples = _trace.samples();
    char buf[80];
    std::snprintf(buf, sizeof(buf), "%s \xC2\xB7 %lu s \xC2\xB7 %.1f g", lv_label_get_text(_name),
                  static_cast<unsigned long>(_elapsedMs / 1000), _weight);
    lv_label_set_text(_graphTitle, buf);

    const uint16_t n = samples.size() < 2 ? 2 : static_cast<uint16_t>(samples.size());
    lv_chart_set_point_count(_chart, n);
    const float maxWeight = std::max(_trace.maxWeight(), 1.0f);
    lv_chart_set_range(_chart, LV_CHART_AXIS_SECONDARY_Y, 0, static_cast<lv_coord_t>(maxWeight * 11.0f));
    for (uint16_t i = 0; i < n; i++) {
        const bool has = i < samples.size();
        lv_chart_set_value_by_id(_chart, _pressureSeries, i,
                                 has ? static_cast<lv_coord_t>(samples[i].pressure * 10.0f) : LV_CHART_POINT_NONE);
        lv_chart_set_value_by_id(_chart, _flowSeries, i,
                                 has ? static_cast<lv_coord_t>(samples[i].flow * 10.0f) : LV_CHART_POINT_NONE);
        lv_chart_set_value_by_id(_chart, _weightSeries, i,
                                 has ? static_cast<lv_coord_t>(samples[i].weight * 10.0f) : LV_CHART_POINT_NONE);
    }
    lv_chart_refresh(_chart);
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
    if (_view != View::Hidden && (_controller->getMode() != MODE_BREW || _controller->isErrorState())) {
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
    if (self->_view == View::Done)
        self->goHome();
}

void DrinksShot::onStop(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    self->_controller->deactivate();
}

void DrinksShot::onGraph(lv_event_t *e) {
    auto *self = static_cast<DrinksShot *>(lv_event_get_user_data(e));
    self->show(View::Graph);
}

void DrinksShot::onBack(lv_event_t *e) { static_cast<DrinksShot *>(lv_event_get_user_data(e))->goHome(); }
