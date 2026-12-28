#ifndef DRINKS_HOME_H
#define DRINKS_HOME_H

#include <atomic>
#include <cstdint>
#include <functional>
#include <lvgl.h>
#include <string>
#include <vector>

#include <Drinks.h>
#include <GroupView.h>
#include <GuardView.h>
#include <WarmUp.h>

#include "DrinksWidgets.h"
#include <WideUiFirst.h> // the wide layout's screens and objects, ahead of upstream's same-guarded headers

class Controller;
class DefaultUI;

// The wide display's home (#384): while the machine warms, the boiler temperature, big; once warm, the drinks, four in
// view, in a row that scrolls by columns under the finger. Drawn in code on LVGL's top layer over upstream's brew screen, below
// the status bar, because the EEZ project must keep upstream's list of screens (ADR 47). Upstream's screens stay for everything
// else: the menu, steam, water, grind, settings, and the shot for now.
//
// Coloured parts are drawn white and then multiplied by one gradient over the whole view, so the number, the line and
// the buttons look cut out of a single colour that is a little lighter at the top.
class DrinksHome {
  public:
    DrinksHome(Controller *controller, DefaultUI *ui);

    // The dark themes' white becomes the drinks' cream. Before ui_init().
    static void creamThemes();
    void init();
    // Every UI loop. Shows the home over the brew screen when the machine idles in brew mode, hides it otherwise.
    void loop(ScreensEnum current, ScreensEnum target);

    // For the tests over the simulator's HTTP routes.
    bool visible() const { return _visible; }
    lv_obj_t *root() const { return _root; }
    bool numberShown() const { return _visible && _showingNumber; }
    // A saved profile can change a drink's label or icon without changing the drink; any task may call this.
    void onProfileSaved() { _profilesChanged = true; }

    // A tap on a drink, once applied, opens its brew screen here.
    void onOpenDrink(std::function<void(const drinks::Drink &)> open) { _openDrink = std::move(open); }
    // Called while the home idles, with the selected drink, so that its brew screen can be drawn ahead.
    // Whether another drinks screen lies over the home: the brew screen, a shot or a mode screen.
    void coveredBy(std::function<bool()> covered) { _coveredBy = std::move(covered); }
    void onIdleDrink(std::function<void(const drinks::Drink &)> idle) { _idleDrink = std::move(idle); }
    // The picture taken for the sheet, if it is current and `bytes` long.
    drinks_ui::DrinksPicture pictureOfDrinks(uint32_t bytes) const;

  private:
    enum class Sheet : uint8_t { None, Status, Descale, Backflush };
    static constexpr int kSheetActions = 7;
    // What a selection changes on a drink's column, so that a tap restyles it without building the row again.
    struct Cell {
        lv_obj_t *button;
        lv_obj_t *icon;
        lv_obj_t *play;
        lv_obj_t *playMark;
        lv_obj_t *steam; // null on a drink without steam afterwards
        lv_obj_t *name;
        int8_t selected; // as drawn: -1 until first styled
    };
    // What the row shows of a drink's profile: the icon an Auto drink takes from its weight.
    struct Look {
        const lv_img_dsc_t *icon;
    };

    Controller *_controller;
    DefaultUI *_ui;
    std::function<void(const drinks::Drink &)> _openDrink;
    lv_obj_t *_sheetButtons[kSheetActions]{};
    lv_obj_t *_topEdge = nullptr; // over the status bar: a swipe that starts there is the drinks'
    lv_obj_t *_infoHit = nullptr; // a tap on the status bar's Wi-Fi icon opens the info screen
    lv_point_t _infoPress{0, 0};
    bool _infoMoved = false;
    std::function<bool()> _coveredBy;
    lv_obj_t *_downArrow = nullptr; // the sheet's arrow, in the status bar
    lv_obj_t *_sheetNames[kSheetActions]{};
    bool _sheetHasGrind = false;
    bool _sheetPlaced = false;
    void placeSheetActions();
    std::function<void(const drinks::Drink &)> _idleDrink;
    warm_up::Tracker _warm;

    lv_obj_t *_root = nullptr;
    lv_obj_t *_numberView = nullptr;
    lv_obj_t *_number = nullptr;
    lv_obj_t *_numberTarget = nullptr; // the boiler's target, at the end of the bar
    lv_obj_t *_numberLeft = nullptr;   // the time left, at the bar's start
    lv_obj_t *_numberPill = nullptr;   // BOOST or COOLING
    lv_obj_t *_numberPillText = nullptr;
    group_view::GroupView _group;
    lv_obj_t *_groupHint = nullptr; // on the status bar
    bool _groupHintWanted = false;
    bool _wasWarm = false;
    bool _showingNumberBefore = false;
    lv_obj_t *_barTrack = nullptr;
    lv_obj_t *_bar = nullptr;
    lv_obj_t *_drinksView = nullptr;
    lv_obj_t *_strip = nullptr; // the scrolling row of drinks
    drinks_ui::Tint _tint;      // the multiply layer
    lv_obj_t *_dots = nullptr;
    lv_obj_t *_sheet = nullptr;
    lv_obj_t *_ask = nullptr; // asks before a backflush, before a descale, its rinse and after it
    lv_obj_t *_askTitle = nullptr;
    lv_obj_t *_askText = nullptr;
    lv_obj_t *_askLeft = nullptr; // the buttons' labels
    lv_obj_t *_askRight = nullptr;
    std::string _afterCleaning; // the drink to select again once the cleaning has ended
    // The one-tank descale (DescalePlan.h): descaler, then the question to rinse, the rinse, and the question after it.
    // A backflush only runs.
    enum class Cleaning : uint8_t { None, Descaling, AskRinse, Rinsing, AskAgain, Backflushing };
    Cleaning _cleaning = Cleaning::None;
    unsigned long _cleaningStartedMs = 0; // millis() at its start, to know its process from an older one
    bool _cleaningRan = false;            // seen running since
    bool _cleaningNearEnd = false;        // when last seen running: at the end of its last step

    bool _visible = false;
    bool _showingNumber = true;
    bool _touched = false;
    uint32_t _lastTouchMs = 0;
    uint32_t _lastUpdateMs = 0;
    Sheet _sheetShown = Sheet::None;
    std::vector<drinks::Drink> _drinks;
    std::string _selectedId;
    std::vector<Cell> _cells;
    std::vector<Look> _looks;
    // While the row moves, a picture of it moves instead: one image is far quicker to draw than its buttons and labels.
    lv_obj_t *_row = nullptr;  // the columns, as wide as all of them
    lv_obj_t *_shot = nullptr; // the picture of _row, shown in its place while the row moves
    lv_img_dsc_t _shotDsc{};
    void *_shotBuf = nullptr;
    void *_underBuf = nullptr; // the drinks and the sheet, for a driver that pulls the sheet with the finger
    void *_sheetBuf = nullptr;
    uint32_t _pullBytes = 0;
    bool _pullStale = true;
    uint32_t _version = 1;                                 // see DrinksPicture
    void changed();                                        // the drinks or the sheet look different
    ScreensEnum _fontScreen = static_cast<ScreensEnum>(0); // the screen the status bar's font was last set on
    uint32_t _shotBytes = 0;
    lv_coord_t _slidTo = 0;    // where the driver's slide settled
    bool _pressOnShot = false; // the touch began on the picture, while the row settled
    bool _shotHeld = false;    // the picture stays after a slide by the driver, for the next swipe
    bool _shotStale = true;    // _row has changed since the picture was taken
    bool _rowBuilt = false;    // the row's objects match _drinks; false: build them again
    lv_color_t _ink{};         // the drinks' colour
    int _inkStep = -2;         // _ink's step of the warm-up colour, -1 once warm
    int _dotsFirst = -1;
    int _dotsCount = -1;
    std::atomic<bool> _profilesChanged{false};
    bool _flushHeld = false;    // the flush setting as the touch on Flush began
    uint32_t _flushPressMs = 0; // when that touch began
    lv_point_t _flushOrigin{0, 0};
    bool _flushOriginSet = false;
    bool _flushMoved = false;   // the touch moved, or its held flush already started: it starts none
    bool _flushWatched = false; // a held flush runs: a finger that moves now stops it (watchHeldFlush())
    bool stillHeld();
    void watchHeldFlush();
    lv_point_t _pressPoint{0, 0}; // where the touch on a drink or a sheet button began
    std::string _shownKey;        // what the row was built from, to rebuild only on a change

    bool shouldShow(ScreensEnum current, ScreensEnum target) const;
    void update(uint32_t now);
    void buildNumberView();
    void buildSheet();
    void rebuildDrinks();
    void applySelection();
    void applyInk(); // recolours the built row in place
    void updateDots();
    void settleStrip(lv_anim_enable_t anim);
    bool slideByDriver(); // the panel's driver slides the picture with the finger, where it can
    bool pullSheetByDriver(bool opening);
    void buildAsk();
    static void onAskButton(lv_event_t *e);
    void restoreAfterCleaning();
    void askDescale(Cleaning stage);
    void askBackflush();
    void wordAsk(const char *title, const char *text, const char *left, const char *right);
    bool runDescale(bool rinse);
    void runBackflush();
    void startCleaning(Cleaning stage);
    bool cleaningRuns() const;
    void watchCleaning();
    bool fading() const;    // the drinks still fade in over the number
    void endFade();         // shows them in full at once
    bool takePull();        // the pictures for pullSheetByDriver; false if it could not
    bool takeShot();        // draws _row into the picture, if it changed; false if it could not
    void showShot(bool on); // the picture in place of the row, or the row again
    void setTint(lv_color_t top, lv_color_t bottom);
    void showSheet(Sheet sheet);
    void touch();
    void onDrinkTapped(size_t index);
    bool takeSwipe();
    void onGesture(lv_dir_t dir);

    static void onRootEvent(lv_event_t *e);
    static void onDrinkEvent(lv_event_t *e);
    static void onSheetButton(lv_event_t *e);
    static void onTopEdge(lv_event_t *e);
    static void onInfo(lv_event_t *e);
    bool covered() const;
    static void onStripScroll(lv_event_t *e);
};

#endif // DRINKS_HOME_H
