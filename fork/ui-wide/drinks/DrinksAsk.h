#ifndef DRINKS_ASK_H
#define DRINKS_ASK_H

#include <WideUiFirst.h> // the wide layout's screens and objects, ahead of upstream's same-guarded headers
#include <lvgl.h>
#include <string>

class Controller;
class DefaultUI;

// A question in the drinks' look, over every drinks screen. Before a shot: the group head still warms
// (DrinksPlugin::askBeforeBrew(): Wait or Brew now), or the controller's brew confirm, for a boiler off its target or
// a warning set to Error. Before cooling the boiler: Back or Cool; and how the cooling ended, with OK.
class DrinksAsk {
  public:
    DrinksAsk(Controller *controller, DefaultUI *ui) : _controller(controller), _ui(ui) {}
    void init();
    void loop();
    bool visible() const { return _shown != Question::None; }

  private:
    enum class Question { None, Group, Warnings, Cool, Cooled };
    static void onButton(lv_event_t *e);
    void show(Question q);
    static void fill(lv_obj_t *text, bool filled); // the button around a text
    void wordWarnings();

    Controller *_controller;
    DefaultUI *_ui;
    lv_obj_t *_root = nullptr;
    lv_obj_t *_title = nullptr;
    lv_obj_t *_text = nullptr;
    lv_obj_t *_noLabel = nullptr; // each in its button
    lv_obj_t *_yes = nullptr;
    lv_obj_t *_yesLabel = nullptr;
    Question _shown = Question::None;
    std::string _warningsTitle; // the brew confirm's wording
    std::string _warnings;
    bool _offTarget = false;
    std::string _coolText;
    std::string _groupText;
    bool _askedOffTarget = false; // the brew confirm was raised for the boiler off its target
    bool _askedError = false;     // and for a warning set to Error
    uint8_t _result = 0;          // how the cooling ended, as shown
    bool _resultSeen = false;     // its OK pressed: the module keeps the result a while longer
};

#endif // DRINKS_ASK_H
