#ifndef DRINKS_ASK_H
#define DRINKS_ASK_H

#include <lvgl.h>

// A question in the drinks' look, over every drinks screen: for now whether to brew before the group head is warm
// (DrinksPlugin::askBeforeBrew()). Wait closes it; Brew now brews.
class DrinksAsk {
  public:
    void init();
    void loop();
    bool visible() const { return _shown; }

  private:
    static void onButton(lv_event_t *e);

    lv_obj_t *_root = nullptr;
    bool _shown = false;
};

#endif // DRINKS_ASK_H
