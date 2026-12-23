#ifndef DRINKS_SHOT_H
#define DRINKS_SHOT_H

#include <cstdint>
#include <lvgl.h>
#include <string>

#include <Drinks.h>
#include <ShotTrace.h>

class Controller;
class DefaultUI;
class DrinksGraph;

// The wide display's shot (#385): while a brew runs, the coffee rises in the cup over black, with the weight, the time
// and a stop button; before it, the drink's brew screen with a start button; when it ends, a summary for 10 s with the shot's
// graph one tap away. Drawn on LVGL's top layer above the drinks home and upstream's status screen, below the status bar. Utility
// brews (flush, descale) keep upstream's screens.
class DrinksShot {
  public:
    DrinksShot(Controller *controller, DefaultUI *ui);

    void init();
    // Every UI loop, after the drinks home's, so the shot covers it.
    void loop();

    // The drink's brew screen, idle: its target and a start button. The brew switch or start runs it.
    void open(const drinks::Drink &drink);

    // For the tests over the simulator's HTTP routes.
    bool visible() const { return _view != View::Hidden; }

  private:
    enum class View : uint8_t { Hidden, Ready, Running, Done, Graph };

    Controller *_controller;
    DefaultUI *_ui;
    shot_trace::Trace _trace;
    View _view = View::Hidden;
    uint32_t _lastUpdateMs = 0;
    uint32_t _doneAtMs = 0;
    float _targetWeight = 0.0f;
    float _totalS = 0.0f;
    float _dose = 0.0f;
    float _weight = 0.0f;
    uint32_t _elapsedMs = 0;
    uint32_t _completeSinceMs = 0; // when the left shot was first seen complete; 0: not yet
    bool _clearPending = false;    // left the summary; the controller drops the shot once it settles
    bool _trackedRun = false;      // the brew now running is one this screen follows

    lv_obj_t *_root = nullptr;
    lv_obj_t *_coffee = nullptr;
    // The crema's surface: a wave and a few bubbles that drift along it while the shot runs.
    static constexpr int kFoamPoints = 28;
    static constexpr int kBubbles = 7;
    lv_obj_t *_foam = nullptr;
    lv_obj_t *_foamLight = nullptr;
    lv_point_t _foamPts[kFoamPoints]{};
    lv_point_t _foamLightPts[kFoamPoints]{};
    lv_obj_t *_bubbles[kBubbles]{};
    lv_timer_t *_foamTimer = nullptr;
    int _surfaceY = 0; // the coffee's top, in the root's coordinates
    lv_obj_t *_icon = nullptr;
    lv_obj_t *_name = nullptr;
    lv_obj_t *_profile = nullptr;
    lv_obj_t *_number = nullptr;
    lv_obj_t *_unit = nullptr;
    lv_obj_t *_sub = nullptr;
    lv_obj_t *_stop = nullptr;
    lv_obj_t *_start = nullptr;
    lv_obj_t *_startLabel = nullptr;
    lv_point_t _startPress{0, 0};  // where the touch on Start began
    lv_obj_t *_backHint = nullptr; // the arrow for the swipe back to the drinks
    uint32_t _readyAtMs = 0;
    std::string _drinkId; // the drink the brew screen shows
    lv_obj_t *_graphButton = nullptr;
    lv_obj_t *_graphLabel = nullptr;
    lv_obj_t *_homeIn = nullptr;
    DrinksGraph *_graph = nullptr;

    void show(View view);
    void goHome();
    void clearWhenSettled(uint32_t now);
    void startRun(const std::string &name, const std::string &profile, const lv_img_dsc_t *icon);
    void updateRunning();
    void updateDone(uint32_t now);
    void setFill(float f);
    void drawFoam();

    static void onRootClicked(lv_event_t *e); // also a swipe down
    static void onStop(lv_event_t *e);
    static void onStart(lv_event_t *e);
    static void onGraph(lv_event_t *e);
    static void onFoamTimer(lv_timer_t *t);
};

#endif // DRINKS_SHOT_H
