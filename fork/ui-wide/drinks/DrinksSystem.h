#ifndef DRINKS_SYSTEM_H
#define DRINKS_SYSTEM_H

#include "DrinksWidgets.h"
#include <IdleClock.h>
#include <StartScreen.h>
#include <WideUiFirst.h> // the wide layout's screens and objects, ahead of upstream's same-guarded headers
#include <functional>
#include <lvgl.h>

class Controller;
class DefaultUI;

// The screens around the drinks, in their look, over upstream's (Petr, 2026-12-24: no stock screen in the drinks UI):
// - the start: a cup that fills with the display, the network and the controller, until the next screen can show
//   complete (#547, fork/display/StartScreen.h);
// - standby, which is also the error screen: the clock, and upstream's status line under it (waiting
//   for the controller, a fault, an update, the autotune), in red while the machine is in an error state;
// - the same clock while the machine is on, once nobody has used it for ten minutes (#604, fork/display/IdleClock.h): the
//   boiler's temperature under it, and a touch leads back to the screen it covers;
// - the welcome of a first start, with the QR code to set the machine up, and Continue;
// - Info, from the sheet's Wi-Fi button: the QR code of the web UI, the versions and the network;
// - a cleaning program running (descale, a timed flush): its step, the time and Stop; or the boiler cooling through the
//   steam wand (#470): its temperature falling to the shot's; or a pump tool of the web UI (#645).
// Upstream's screen stays under it, and the controller's own handling of each case is unchanged.
class DrinksSystem {
  public:
    DrinksSystem(Controller *controller, DefaultUI *ui) : _controller(controller), _ui(ui) {}
    void init();
    void loop();
    bool visible() const { return _view != View::Hidden; }
    // While this says so, the cleaning program's view waits behind what covers it (the drinks' own shot).
    void coveredBy(std::function<bool()> covered) { _coveredBy = std::move(covered); }

    // Says whether a question shows: a new one wakes the display from the clock, as a touch does.
    void questionShown(std::function<bool()> question) { _question = std::move(question); }

  private:
    enum class View { Hidden, Start, Standby, Welcome, Info, Program };
    enum class Code { None, JoinWifi, WebUi };
    void build();
    void buildStart();
    bool updateStart(uint32_t now);
    void fillCup(int parts);
    void buildStandby();
    void buildAccess();
    void buildProgram();
    void show(View view);
    bool updateIdleClock(uint32_t now);
    void updateStandby();
    bool updateFault();
    void updateAccess();
    void updateProgram();

    static void onWake(lv_event_t *e);
    static void onStartTap(lv_event_t *e);
    static void onContinue(lv_event_t *e);
    static void onInfoBack(lv_event_t *e);
    static void onStop(lv_event_t *e);

    Controller *_controller;
    DefaultUI *_ui;
    std::function<bool()> _coveredBy;
    std::function<bool()> _question;
    idle_clock::Tracker _idleClock;
    bool _idle = false; // the clock shows over a screen in use, not on standby
    bool _questionShown = false;
    uint32_t _questionAtMs = 0;
    View _view = View::Hidden;
    uint32_t _lastUpdateMs = 0;

    start_screen::Tracker _startTracker;
    lv_obj_t *_start = nullptr; // the whole screen; deleted once the start is over
    lv_obj_t *_startCoffee = nullptr;
    lv_obj_t *_startText = nullptr;
    int _startParts = 0;

    lv_obj_t *_standby = nullptr; // the whole screen, status bar included
    lv_obj_t *_clock = nullptr;
    lv_obj_t *_status = nullptr;
    lv_obj_t *_wakeHint = nullptr;
    lv_obj_t *_fault = nullptr; // in the clock's place while brewing cannot run: what is wrong and what to do
    lv_obj_t *_faultClock = nullptr;
    lv_obj_t *_faultTitle = nullptr;
    lv_obj_t *_faultStep = nullptr;

    lv_obj_t *_access = nullptr; // the welcome and Info: a QR code and text beside it
    lv_obj_t *_qr = nullptr;
    lv_obj_t *_accessTitle = nullptr;
    lv_obj_t *_accessText = nullptr;
    lv_obj_t *_continue = nullptr;
    lv_obj_t *_backHint = nullptr;
    bool _qrFilled = false;
    Code _code = Code::None; // what the QR code leads to

    lv_obj_t *_program = nullptr; // under the status bar
    lv_obj_t *_programSymbol = nullptr;
    lv_obj_t *_programSnow = nullptr; // in the symbol's place while the boiler cools
    bool _cooling = false;
    bool _snowShown = false;
    float _coolFrom = 0.0f; // C, where the cooling started, for its bar
    lv_obj_t *_programName = nullptr;
    lv_obj_t *_programStep = nullptr;
    lv_obj_t *_programTime = nullptr;
    lv_obj_t *_programTotal = nullptr;
    // A flush in the shot's look (Petr, 2026-12-25): water rising behind the seconds left.
    drinks_ui::Rising _water;
    lv_obj_t *_flushLeft = nullptr;
    lv_obj_t *_flushUnit = nullptr;
    lv_obj_t *_flushOf = nullptr;
    bool _flush = false;
    // A descale in the same look: the step's time left big, its name under it, the steps as segments and the total.
    drinks_ui::Segments _steps;
    lv_obj_t *_stepsTotal = nullptr;
    bool _descale = false;
    lv_obj_t *_programTrack = nullptr;
    lv_obj_t *_programBar = nullptr;
    lv_obj_t *_stop = nullptr;
    drinks_ui::ActivityBadge _badge;
};

#endif // DRINKS_SYSTEM_H
