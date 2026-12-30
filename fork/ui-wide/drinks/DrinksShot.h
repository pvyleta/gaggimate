#ifndef DRINKS_SHOT_H
#define DRINKS_SHOT_H

#include "DrinksWidgets.h"
#include <cstdint>
#include <functional>
#include <lvgl.h>
#include <string>
#include <vector>

#include <Drinks.h>
#include <GuardView.h>
#include <ShotTrace.h>

class Controller;
class DefaultUI;
class DrinksGraph;

// The wide display's shot (#385): while a brew runs, the coffee rises in the cup over black, with the weight, the time
// and a stop button; before it, the drink's brew screen with a start button; when it ends, a summary for 30 s with the shot's
// graph one tap away. Drawn on LVGL's top layer above the drinks home and upstream's status screen, below the status bar. Utility
// brews (flush, descale) and the web UI's pump tools (a calibration) show on DrinksSystem's program screen.
class DrinksShot {
  public:
    DrinksShot(Controller *controller, DefaultUI *ui);

    void init();
    // Every UI loop, after the drinks home's, so the shot covers it.
    void loop();

    // The drink's brew screen, idle: its target and a start button. The brew switch or start runs it.
    void open(const drinks::Drink &drink, lv_obj_t *under = nullptr); // under: what the brew screen slides over
    // The picture of the drinks the home keeps for its own sheet, if it is current: the slide need not take its own.
    void pictureOfUnder(std::function<drinks_ui::DrinksPicture(uint32_t bytes)> picture) { _underPicture = std::move(picture); }
    // Whether the drinks are up: leaving the summary waits for them.
    void homeShown(std::function<bool()> shown) { _homeShown = std::move(shown); }
    // While hidden: the drink's brew screen drawn ahead, so that a tap opens it at once. Cheap when it is already.
    void prepare(const drinks::Drink &drink);

    // For the tests over the simulator's HTTP routes.
    bool visible() const { return _view != View::Hidden; }

  private:
    enum class View : uint8_t { Hidden, Ready, Running, Done, Graph, Grinding, Plan };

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
    // The coffee, drawn straight into the frame: its crema's surface is a wave with a few bubbles drifting along it while
    // the shot runs, and a frame redraws only the band the wave moves in.
    static constexpr int kSurfaceW = 536; // kWidth
    static constexpr int kBubbles = 7;
    struct Bubble {
        int16_t x, y, d; // centre and diameter, in the coffee's coordinates
    };
    int16_t _wave[kSurfaceW]{};  // the surface's height at each column, in eighths of a pixel above _surfaceY
    int16_t _shine[kSurfaceW]{}; // the light streak's, the same way
    Bubble _bubbles[kBubbles]{};
    bool _foamOn = false;
    lv_timer_t *_foamTimer = nullptr;
    int _surfaceY = 0;    // the coffee's top, in the root's coordinates
    int _levelTarget = 0; // where the wave's frames carry it
    lv_obj_t *_icon = nullptr;
    lv_obj_t *_name = nullptr;
    lv_obj_t *_profile = nullptr;
    lv_obj_t *_number = nullptr;
    lv_obj_t *_tenths = nullptr;
    lv_obj_t *_caption = nullptr; // the drink and its profile, at the bottom
    lv_obj_t *_under = nullptr;   // the drinks home, which the brew screen slides over
    void *_slideUnder = nullptr;
    void *_slideSheet = nullptr;
    uint32_t _slideBytes = 0;
    std::string _drinkName; // as set, for the graph's title: the label may hold it cut short
    std::string _profileName;
    std::string _preparedKey; // the brew screen that _slideSheet shows; empty: none
    std::function<drinks_ui::DrinksPicture(uint32_t bytes)> _underPicture;
    uint32_t _underVersion = 0;       // of the drinks in _slideUnder; 0: unknown
    std::vector<lv_color_t> _bandBuf; // the band pushRows sends
    // A label over the band, drawn once over black: its pixels are its colour scaled by its coverage, so it can be
    // laid over the coffee in the band without LVGL drawing it again each frame.
    struct Overlay {
        lv_obj_t *obj = nullptr;
        lv_area_t area{};   // what the picture covers, on screen
        uint32_t sig = 0;   // the text, font and place it was drawn with
        lv_color_t color{}; // the label's text colour
        std::vector<lv_color_t> pixels;
    };
    std::vector<Overlay> _overlays;
    bool overlay(lv_obj_t *label, Overlay &out); // false: not drawn, so LVGL must draw what it covers
    void blendOverlay(const Overlay &o, lv_color_t *buf, const lv_area_t &part) const;
    void drawChildInto(lv_obj_t *child, lv_color_t *buf, const lv_area_t &part) const;
    lv_obj_t *_unit = nullptr;
    lv_obj_t *_sub = nullptr;
    lv_obj_t *_stop = nullptr;
    lv_obj_t *_start = nullptr;
    lv_obj_t *_startLabel = nullptr;
    bool _startGrinds = false; // the label under Start says Grind
    lv_obj_t *_play = nullptr;
    lv_obj_t *_snow = nullptr; // Start's picture while it cools the boiler
    bool _startCools = false;  // the boiler is too hot to brew: Start cools it
    bool _hotShown = false;    // the middle shows the boiler too hot
    std::function<bool()> _homeShown;
    uint32_t _leavingSinceMs = 0;  // leaving the summary: it stays until the drinks are up
    lv_point_t _touchPress{0, 0};  // where the touch was first reported, possibly stale
    lv_point_t _touchOrigin{0, 0}; // its first point that differs from that
    bool _touchOriginSet = false;
    bool _touchMoved = false;
    bool _stopHeld = false;        // the press that stopped the shot is still down
    bool _graphFromStop = false;   // Graph's press is that same press
    lv_obj_t *_backHint = nullptr; // the arrow for the swipe back to the drinks
    uint32_t _readyAtMs = 0;
    uint32_t _openedAtMs = 0;       // when a tap opened the brew screen
    bool _backAfterCooling = false; // the boiler cools from the brew screen, which comes back after it
    std::string _drinkId;           // the drink the brew screen shows
    lv_obj_t *_graphButton = nullptr;
    lv_obj_t *_graphLabel = nullptr;
    lv_obj_t *_steamButton = nullptr;
    lv_obj_t *_steamLabel = nullptr;
    bool _steamShown = false;         // Steam stands in Graph's place
    lv_obj_t *_tinted = nullptr;      // the screen whose status bar shows the summary's coffee
    lv_obj_t *_stripScreen = nullptr; // the screen the rising coffee is drawn on, behind the status bar
    drinks_ui::ActivityBadge _badge;  // while it brews or grinds: a ring around Stop, a pill under it
    lv_obj_t *_groupHint = nullptr;   // the group head still warms: a shot asks first
    void updateGroupHint(View view);
    void showBoiler(bool ready, const guard_view::GuardView &boiler);
    DrinksGraph *_graph = nullptr;

    void show(View view);
    void goHome();
    void clearWhenSettled(uint32_t now);
    void startRun(const std::string &name, const std::string &profile, const lv_img_dsc_t *icon);
    void updateRunning();
    void startGrind();
    void updateGrind(bool byWeight, float grams, uint32_t elapsedMs, float target);
    void placeNumber();
    std::string keyOf(const drinks::Drink &drink) const; // all a brew screen shows of the drink
    void fill(const drinks::Drink &drink);
    bool takeSheet(const drinks::Drink &drink); // the filled brew screen into _slideSheet; false if it could not
    void setChildren(View view);
    void tintStatusBar();
    bool slideBuffers();
    // Their picture, for slideIn and pullOut; null if it could not be taken. shown: they are what the panel shows now.
    const uint16_t *drinksUnder(bool shown);
    bool slideIn(const drinks::Drink &drink); // the filled brew screen; false if it did not come up
    bool pullOut();                           // under the finger, back to the drinks; false if the driver cannot
    void leave();
    void setCaption(const std::string &name, const std::string &profile);
    void setCaptionText(const char *text);
    void setStartLabel(bool grind);
    bool releasedOnStart() const;
    static void onTrack(lv_event_t *e);
    void start();
    static void coffeeRow(int ly, int y, lv_color_t out[4]);
    void updateDone(uint32_t now);
    void setFill(float f, bool glide = false);
    void drawFoam(int oldSurface); // moves the wave on, and redraws its band and the rows the level left
    void invalidateRows(int top, int bottom);
    bool pushRows(const lv_area_t &rows); // sends the band to the panel where it can; false if LVGL must draw it
    void drawCoffee(lv_color_t *buf, const lv_area_t &bufArea, const lv_area_t &clip) const;
    static void onDrawCoffee(lv_event_t *e);
    static void onDrawStrip(lv_event_t *e);
    void followScreen();
    void invalidateStrip(int top);

    static void onRootClicked(lv_event_t *e); // also a swipe up
    static void onStop(lv_event_t *e);
    static void onStart(lv_event_t *e);
    static void onGraph(lv_event_t *e);
    static void onSteam(lv_event_t *e);
    static void onFoamTimer(lv_timer_t *t);
};

#endif // DRINKS_SHOT_H
