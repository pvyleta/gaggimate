#ifndef DRINKS_ROW_H
#define DRINKS_ROW_H

#include <cstdint>
#include <functional>
#include <lvgl.h>

class DefaultUI;

// A row of columns, wider than the screen, that follows the finger sideways and settles on a column: the drinks, and the
// sheet's buttons. While it moves, a picture of it moves instead: one image is far quicker to draw than its buttons and
// labels, and the panel's driver slides it without LVGL where it can.
class DrinksRow {
  public:
    struct Events {
        std::function<void()> touched; // a touch on the row, or its movement
        std::function<void()> moved;   // it shows other columns
        // Just before the picture is taken.
        std::function<void()> beforePicture;
        // PRESSED, PRESSING and CLICKED of a touch that began on the picture, while the row settled: no button gets it. The
        // column is the one under the finger, `x` the finger's place within it.
        std::function<void(int column, int x, lv_event_code_t code)> onPicture;
    };

    // `background` fills the row where it has to be more than black.
    void create(lv_obj_t *parent, DefaultUI *ui, lv_coord_t height, lv_coord_t columnW, lv_color_t background, Events events);
    // Holds the columns, each columnW wide; the caller fills it and then calls layOut().
    lv_obj_t *content() const { return _row; }
    void setColumns(int count);
    void layOut();
    // The column at the left edge, and whether the row shows its beginning.
    int first() const;
    bool atStart() const;
    void toStart();

    void changed() { _stale = true; } // the content looks different from the picture
    bool pictureStale() const { return _stale; }
    bool pictureHeld() const { return _held; }
    bool takePicture();        // if the content changed; false if it could not
    void showPicture(bool on); // in place of the content, or the content again

  private:
    DefaultUI *_ui = nullptr;
    Events _events;
    lv_coord_t _height = 0;
    lv_coord_t _columnW = 1;
    int _columns = 0;
    lv_obj_t *_strip = nullptr; // what scrolls
    lv_obj_t *_row = nullptr;   // the columns, as wide as all of them
    lv_obj_t *_picture = nullptr;
    lv_img_dsc_t _dsc{};
    void *_buf = nullptr;
    uint32_t _bytes = 0;
    lv_coord_t _slidTo = 0;       // where the driver's slide settled
    bool _pressOnPicture = false; // the touch began on the picture, while the row settled
    bool _held = false;           // the picture stays after a slide by the driver, for the next swipe
    bool _stale = true;
    bool _placing = false; // the code scrolls it, not a finger

    lv_coord_t last() const; // the furthest it scrolls
    void settle(lv_anim_enable_t anim);
    bool slideByDriver();
    void onPress(lv_event_code_t code);
    static void onEvent(lv_event_t *e);
};

#endif // DRINKS_ROW_H
