#ifndef DRINKS_MODE_H
#define DRINKS_MODE_H

#include "DrinksWidgets.h"
#include <functional>
#include <lvgl.h>

class Controller;
class DefaultUI;

// Steam, hot water and grinding from the drinks sheet, in the drinks' look (#423): the mode's icon in the first
// column, its number big in the middle (the temperature, coloured from cold blue to warm amber as it heats, the ml
// while water pours, or the grind), its target under it with minus and plus, and in the last column what the mode does: Ready
// once steam is hot (a tap turns steam off), Start and Stop for water and the grind. A swipe up goes back to the drinks.
// Covers upstream's mode screens while the machine is in one of these modes.
class DrinksMode {
  public:
    DrinksMode(Controller *controller, DefaultUI *ui);
    void init();
    void loop();
    bool visible() const { return _shownMode >= 0; }
    // While this says so, the screen waits behind what covers it.
    void coveredBy(std::function<bool()> covered) { _coveredBy = std::move(covered); }

  private:
    std::function<bool()> _coveredBy;
    void setTarget(const char *text);
    void stepGrind(int direction);
    void build();
    void show(int mode);
    void update();
    void leave(); // stops what runs and goes back to the drinks
    bool updatePour();
    void setNumber(const char *text, bool temperature);
    void setAction(bool running);
    void showBadge(const char *word, lv_color_t colour, float progress);
    bool grindByWeight() const;

    static void onGesture(lv_event_t *e);
    static void onMinus(lv_event_t *e);
    static void onPlus(lv_event_t *e);
    static void onAction(lv_event_t *e);

    Controller *_controller;
    DefaultUI *_ui;
    lv_obj_t *_root = nullptr;
    lv_obj_t *_icon = nullptr;
    lv_obj_t *_symbol = nullptr; // water's drop: no picture of its own
    lv_obj_t *_name = nullptr;
    lv_obj_t *_number = nullptr;
    lv_obj_t *_unit = nullptr;
    drinks_ui::Tint _tint; // over the number only: its colour from top to bottom
    lv_obj_t *_target = nullptr;
    lv_obj_t *_minus = nullptr;
    lv_obj_t *_plus = nullptr;
    lv_obj_t *_action = nullptr;
    lv_obj_t *_actionGlyph = nullptr;
    lv_obj_t *_actionPuff = nullptr;
    lv_obj_t *_actionLabel = nullptr;
    drinks_ui::ActivityBadge _badge; // what runs: a ring around the action, a pill under it
    bool _numberIsTemperature = false;
    unsigned long _pourStarted = 0; // which pour _pouredMl belongs to
    float _pouredMl = 0.0f;         // the last pour's, kept after Stop until the screen is left
    int _shownMode = -1;
    int _actionState = -1; // what the last column shows: 0 heating, 1 ready, 2 start, 3 stop
    uint32_t _lastUpdateMs = 0;
};

#endif // DRINKS_MODE_H
