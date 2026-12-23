#ifndef DRINKS_GRAPH_H
#define DRINKS_GRAPH_H

#include <functional>
#include <lvgl.h>

#include <ShotTrace.h>

// A shot's graph over the drinks screens (#385): pressure and flow on one scale, the weight on its own, and a Back
// button. The shot's summary and the shot history both show it.
class DrinksGraph {
  public:
    // Covers `parent` whole, hidden until show(). onBack runs on Back.
    DrinksGraph(lv_obj_t *parent, std::function<void()> onBack);

    // The third line is the weight, in g, or what `thirdKey` names. A value below 0, in any line, is not drawn.
    void show(const char *title, const shot_trace::Trace &trace, const char *thirdKey = "g");
    void hide();
    bool visible() const;

  private:
    std::function<void()> _onBack;
    lv_obj_t *_root = nullptr;
    lv_obj_t *_title = nullptr;
    lv_obj_t *_chart = nullptr;
    lv_obj_t *_thirdKey = nullptr;
    lv_chart_series_t *_pressureSeries = nullptr;
    lv_chart_series_t *_flowSeries = nullptr;
    lv_chart_series_t *_weightSeries = nullptr;

    static void onBackClicked(lv_event_t *e);
};

#endif // DRINKS_GRAPH_H
