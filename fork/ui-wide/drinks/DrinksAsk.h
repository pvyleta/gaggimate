#ifndef DRINKS_ASK_H
#define DRINKS_ASK_H

#include <WideUiFirst.h> // the wide layout's screens and objects, ahead of upstream's same-guarded headers
#include <lvgl.h>
#include <string>

class Controller;
class DefaultUI;

// A question in the drinks' look, over every drinks screen. Two ask before a shot: the group head still warms
// (DrinksPlugin::askBeforeBrew(): Wait or Brew now), or a warning set to Error stands (upstream's brew confirm: Back or
// Brew anyway, with the warnings).
class DrinksAsk {
  public:
    DrinksAsk(Controller *controller, DefaultUI *ui) : _controller(controller), _ui(ui) {}
    void init();
    void loop();
    bool visible() const { return _shown != Question::None; }

  private:
    enum class Question { None, Group, Warnings };
    static void onButton(lv_event_t *e);
    void show(Question q);

    Controller *_controller;
    DefaultUI *_ui;
    lv_obj_t *_root = nullptr;
    lv_obj_t *_title = nullptr;
    lv_obj_t *_text = nullptr;
    lv_obj_t *_noLabel = nullptr;
    lv_obj_t *_yesLabel = nullptr;
    Question _shown = Question::None;
    std::string _warnings;
};

#endif // DRINKS_ASK_H
