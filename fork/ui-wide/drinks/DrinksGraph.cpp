// Built only with the drinks UI: the wide envs without it compile this folder too.
#if defined(GM_DRINKS)

#include "DrinksGraph.h"

#include "DrinksAssets.h"
#include "DrinksWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

using namespace drinks_ui;

const lv_color_t kCream = cream();
const lv_color_t kPressure = lv_color_hex(0x5B9BFF);
const lv_color_t kFlow = lv_color_hex(0x3CC8B4);
const lv_color_t kMutedText = lv_color_hex(0xB8BCC4);
constexpr int kChartX = 40;                                        // right of the bar scale
constexpr int kChartW = kColumnX[3] - kButtonD / 2 - 46 - kChartX; // the weight scale, then the back button
constexpr int kChartY = 32;
constexpr int kChartH = 136;
constexpr int kBarStep = 3; // the bar and ml/s scale: 0, 3, 6, 9, 12

int lineY(int i) { return kChartY + kChartH * i / (DrinksGraph::kLines - 1); } // i from the top

// A round step for the weight scale, so its numbers read as whole grams.
int weightStep(float maxWeight) {
    for (int step : {1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500})
        if (step * (DrinksGraph::kLines - 1) >= maxWeight)
            return step;
    return 1000;
}

} // namespace

DrinksGraph::DrinksGraph(lv_obj_t *parent, std::function<void()> onBack) : _onBack(std::move(onBack)) {
    _root = plain(parent);
    lv_obj_set_size(_root, kWidth, kHeight);
    lv_obj_set_style_bg_color(_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(_root, onBackClicked, LV_EVENT_CLICKED, this); // a tap anywhere is Back too

    // Back: a full-size button in the last column, where the shot's own buttons are.
    lv_obj_t *back = circle(_root, kButtonD, kColumnX[3], kButtonY);
    lv_obj_set_style_border_width(back, 2, 0);
    lv_obj_set_style_border_color(back, kCream, 0);
    lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(back, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(back, onBackClicked, LV_EVENT_CLICKED, this);
    lv_obj_t *arrow = label(back, &lv_font_montserrat_34, kCream);
    lv_label_set_text(arrow, LV_SYMBOL_LEFT);
    lv_obj_align(arrow, LV_ALIGN_CENTER, -2, 0);
    lv_obj_t *backText = label(_root, &drinks_font_text_16, kCream);
    lv_label_set_text(backText, "Back");
    lv_obj_update_layout(backText);
    centreAt(backText, kColumnX[3], 164 - kTop);

    _title = label(_root, &drinks_font_text_16, kCream);
    lv_obj_set_width(_title, kChartW);
    lv_label_set_long_mode(_title, LV_LABEL_LONG_DOT);
    lv_obj_set_height(_title, lv_font_get_line_height(&drinks_font_text_16)); // one line: the dots need a fixed height
    lv_obj_set_pos(_title, kChartX, 6);

    struct Key {
        const char *text;
        lv_color_t color;
    };
    const Key keys[] = {{"bar", kPressure}, {"ml/s", kFlow}, {"g", kCream}};
    int x = kChartX;
    for (int i = 0; i < 3; i++) { // under the chart
        lv_obj_t *k = label(_root, &drinks_font_text_16, keys[i].color);
        lv_label_set_text(k, keys[i].text);
        lv_obj_update_layout(k);
        lv_obj_set_pos(k, x, kHeight - 22);
        x += lv_obj_get_width(k) + 18;
        _thirdKey = k;
    }

    _chart = lv_chart_create(_root);
    lv_obj_clear_flag(_chart, LV_OBJ_FLAG_CLICKABLE); // a tap on it is the graph's own: Back
    lv_obj_set_size(_chart, kChartW, kChartH);
    lv_obj_set_pos(_chart, kChartX, kChartY);
    lv_obj_set_style_bg_opa(_chart, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(_chart, 0, 0);
    lv_obj_set_style_pad_all(_chart, 0, 0);
    lv_obj_set_style_line_color(_chart, lv_color_hex(0x2A2A2A), LV_PART_MAIN);
    lv_obj_set_style_line_width(_chart, 2, LV_PART_ITEMS);
    lv_obj_set_style_size(_chart, 0, LV_PART_INDICATOR); // no dots on the points
    lv_chart_set_type(_chart, LV_CHART_TYPE_LINE);
    lv_chart_set_div_line_count(_chart, kLines, 0);
    lv_chart_set_update_mode(_chart, LV_CHART_UPDATE_MODE_SHIFT);
    // Pressure and flow share the left scale in tenths (0-12); the weight has the right one.
    lv_chart_set_range(_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 120);
    _pressureSeries = lv_chart_add_series(_chart, kPressure, LV_CHART_AXIS_PRIMARY_Y);
    _flowSeries = lv_chart_add_series(_chart, kFlow, LV_CHART_AXIS_PRIMARY_Y);
    _weightSeries = lv_chart_add_series(_chart, kCream, LV_CHART_AXIS_SECONDARY_Y);

    // The scales, in numbers big enough to read: bar and ml/s on the left, the weight on the right, seconds below.
    for (int i = 0; i < kLines; i++) {
        lv_obj_t *bar = label(_root, &drinks_font_text_20, kPressure);
        char text[8];
        std::snprintf(text, sizeof(text), "%d", kBarStep * (kLines - 1 - i));
        lv_label_set_text(bar, text);
        lv_obj_update_layout(bar);
        lv_obj_set_pos(bar, kChartX - 6 - lv_obj_get_width(bar), lineY(i) - lv_obj_get_height(bar) / 2);
        _weightScale[i] = label(_root, &drinks_font_text_16, kCream);
    }
    for (int i = 0; i < kTimes; i++)
        _timeScale[i] = label(_root, &drinks_font_text_16, kMutedText);
    lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
}

void DrinksGraph::show(const char *title, const shot_trace::Trace &trace, const char *thirdKey) {
    const auto &samples = trace.samples();
    lv_label_set_text(_title, title);
    lv_label_set_text(_thirdKey, thirdKey);

    const uint16_t n = samples.size() < 2 ? 2 : static_cast<uint16_t>(samples.size());
    lv_chart_set_point_count(_chart, n);
    const int step = weightStep(std::max(trace.maxWeight(), 1.0f));
    lv_chart_set_range(_chart, LV_CHART_AXIS_SECONDARY_Y, 0, static_cast<lv_coord_t>(step * (kLines - 1) * 10));
    for (int i = 0; i < kLines; i++) {
        lv_label_set_text_fmt(_weightScale[i], "%d", step * (kLines - 1 - i));
        lv_obj_update_layout(_weightScale[i]);
        lv_obj_set_pos(_weightScale[i], kChartX + kChartW + 6, lineY(i) - lv_obj_get_height(_weightScale[i]) / 2);
    }
    // Samples are evenly spaced, so the seconds go evenly along the bottom.
    const float seconds = samples.empty() ? 0.0f : samples.back().tMs / 1000.0f;
    for (int i = 0; i < kTimes; i++) {
        const int s = static_cast<int>(std::lround(seconds * i / (kTimes - 1)));
        if (i == kTimes - 1)
            lv_label_set_text_fmt(_timeScale[i], "%d s", s);
        else
            lv_label_set_text_fmt(_timeScale[i], "%d", s);
        lv_obj_update_layout(_timeScale[i]);
        const int w = lv_obj_get_width(_timeScale[i]);
        const int x = kChartX + kChartW * i / (kTimes - 1) - (i == 0 ? 0 : i == kTimes - 1 ? w : w / 2);
        lv_obj_set_pos(_timeScale[i], x, kChartY + kChartH + 2);
    }
    for (uint16_t i = 0; i < n; i++) {
        const bool has = i < samples.size();
        lv_chart_set_value_by_id(_chart, _pressureSeries, i,
                                 has && samples[i].pressure >= 0.0f ? static_cast<lv_coord_t>(samples[i].pressure * 10.0f)
                                                                    : LV_CHART_POINT_NONE);
        lv_chart_set_value_by_id(_chart, _flowSeries, i,
                                 has && samples[i].flow >= 0.0f ? static_cast<lv_coord_t>(samples[i].flow * 10.0f)
                                                                : LV_CHART_POINT_NONE);
        lv_chart_set_value_by_id(_chart, _weightSeries, i,
                                 has && samples[i].weight >= 0.0f ? static_cast<lv_coord_t>(samples[i].weight * 10.0f)
                                                                  : LV_CHART_POINT_NONE);
    }
    lv_chart_refresh(_chart);
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(_root);
}

void DrinksGraph::hide() { lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN); }

bool DrinksGraph::visible() const { return !lv_obj_has_flag(_root, LV_OBJ_FLAG_HIDDEN); }

void DrinksGraph::onBackClicked(lv_event_t *e) {
    auto *self = static_cast<DrinksGraph *>(lv_event_get_user_data(e));
    if (self->_onBack)
        self->_onBack();
}

#endif // GM_DRINKS
