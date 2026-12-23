#ifndef DRINKS_HISTORY_H
#define DRINKS_HISTORY_H

#include <lvgl.h>
#include <vector>

#include <ShotLogReader.h>
#include <WideUiFirst.h> // the wide layout's screens and objects, ahead of upstream's same-guarded headers

class Controller;
class DrinksGraph;

// Menu > Shot history on the wide display (#385): the newest shots from the shot history plugin's files, newest
// first; a tap shows that shot's graph. Its button is added in code to upstream's menu screen, and the list is drawn on
// LVGL's top layer over the menu, below the status bar.
class DrinksHistory {
  public:
    explicit DrinksHistory(Controller *controller);

    void init();
    // Every UI loop: closes the list when the drinks' screen is left.
    void loop(ScreensEnum current);
    void open(); // from the drinks' sheet

    bool visible() const { return _visible; }

  private:
    Controller *_controller;
    std::vector<shot_log::Shot> _shots;
    bool _visible = false;

    lv_obj_t *_root = nullptr;
    lv_obj_t *_list = nullptr;
    lv_obj_t *_empty = nullptr;
    DrinksGraph *_graph = nullptr;

    void close();
    void load();
    void rebuildList();
    void showShot(size_t index);

    static void onBack(lv_event_t *e);
    static void onRow(lv_event_t *e);
};

#endif // DRINKS_HISTORY_H
