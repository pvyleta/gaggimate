// Built only with the drinks UI: the wide envs without it compile this folder too.
#if defined(GM_DRINKS)

#include "DrinksRow.h"

#include "DrinksWidgets.h"

#include <algorithm>
#include <display/ui/default/DefaultUI.h>
#include <utility>

using namespace drinks_ui;

void DrinksRow::create(lv_obj_t *parent, DefaultUI *ui, lv_coord_t height, lv_coord_t columnW, lv_color_t background,
                       Events events) {
    _ui = ui;
    _events = std::move(events);
    _height = height;
    _columnW = columnW;
    // It scrolls sideways only, a column at a time; an up or down swipe on it stays a gesture for the root.
    _strip = plain(parent);
    lv_obj_set_size(_strip, kWidth, height);
    lv_obj_add_flag(_strip, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_MOMENTUM | LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_clear_flag(_strip, LV_OBJ_FLAG_SCROLL_CHAIN_HOR | LV_OBJ_FLAG_SCROLL_CHAIN_VER);
    lv_obj_set_scroll_dir(_strip, LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(_strip, LV_SCROLLBAR_MODE_OFF);
    // LVGL's own snap can leave a fast throw past the row's end, so the row settles on a column at SCROLL_END here.
    for (lv_event_code_t code :
         {LV_EVENT_SCROLL_BEGIN, LV_EVENT_SCROLL, LV_EVENT_SCROLL_END, LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_CLICKED})
        lv_obj_add_event_cb(_strip, onEvent, code, this);
    _row = plain(_strip);
    lv_obj_set_style_bg_color(_row, background, 0);
    lv_obj_set_style_bg_opa(_row, background.full == lv_color_black().full ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    _picture = lv_img_create(_strip);
    lv_obj_add_flag(_picture, LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
}

void DrinksRow::setColumns(int count) {
    _columns = count;
    // What the columns in view leave of the width comes after the last one, so that the row can scroll to its last place.
    lv_obj_set_size(_row, std::max<lv_coord_t>(static_cast<lv_coord_t>(count) * _columnW + kWidth % _columnW, kWidth), _height);
    _stale = true;
}

void DrinksRow::layOut() {
    lv_obj_update_layout(_strip);
    _placing = true;
    settle(LV_ANIM_OFF); // the row may have shrunk under its scroll
    _placing = false;
}

lv_coord_t DrinksRow::last() const { return static_cast<lv_coord_t>(std::max(0, _columns - kWidth / _columnW) * _columnW); }

int DrinksRow::first() const { return (lv_obj_get_scroll_x(_strip) + _columnW / 2) / _columnW; }

bool DrinksRow::atStart() const { return lv_obj_get_scroll_x(_strip) == 0; }

void DrinksRow::toStart() {
    showPicture(false);
    if (atStart())
        return;
    _placing = true;
    lv_obj_scroll_to_x(_strip, 0, LV_ANIM_OFF);
    _placing = false;
    if (_events.moved)
        _events.moved();
}

void DrinksRow::settle(lv_anim_enable_t anim) {
    const int x = lv_obj_get_scroll_x(_strip);
    const int column = std::min<int>(last(), std::max(0, (x + _columnW / 2) / _columnW * _columnW));
    if (column != x)
        lv_obj_scroll_to_x(_strip, static_cast<lv_coord_t>(column), anim);
}

bool DrinksRow::takePicture() {
#if LV_USE_SNAPSHOT
    if (!_stale)
        return true;
    const uint32_t bytes = lv_snapshot_buf_size_needed(_row, LV_IMG_CF_TRUE_COLOR);
    if (bytes > _bytes) {
        lv_mem_free(_buf);
        _buf = lv_mem_alloc(bytes); // in PSRAM on the device
        _bytes = _buf != nullptr ? bytes : 0;
    }
    if (_events.beforePicture)
        _events.beforePicture();
    if (_buf == nullptr || lv_snapshot_take_to_buf(_row, LV_IMG_CF_TRUE_COLOR, &_dsc, _buf, _bytes) != LV_RES_OK)
        return false;
    lv_img_cache_invalidate_src(&_dsc);
    lv_img_set_src(_picture, &_dsc);
    _stale = false;
    return true;
#else
    return false;
#endif
}

void DrinksRow::showPicture(bool on) {
    if (!on)
        _held = false;
    if (on == !lv_obj_has_flag(_picture, LV_OBJ_FLAG_HIDDEN)) {
        if (on)
            takePicture(); // held since the last slide, and the row may have changed
        return;
    }
    if (on && !takePicture())
        return;
    // The picture first, so that the row keeps its width for the scroll.
    setHidden(on ? _picture : _row, false);
    setHidden(on ? _row : _picture, true);
}

bool DrinksRow::slideByDriver() {
#ifdef GM_DRIVER_SLIDES_STRIP
    // The driver sends the picture straight to the panel, without LVGL drawing a frame: as the profile picker does.
    // Only under a finger: the scroll that ends a slide sends SCROLL_BEGIN too, with no touch behind it.
    Driver *driver = _ui->getPanelDriver();
    if (lv_indev_get_act() == nullptr || driver == nullptr || !driver->canSlideStrip() ||
        lv_obj_has_flag(_picture, LV_OBJ_FLAG_HIDDEN))
        return false;
    lv_area_t at;
    lv_obj_get_coords(_strip, &at);
    StripSlide slide;
    slide.pixels = static_cast<const uint16_t *>(_buf);
    slide.width = static_cast<int16_t>(_dsc.header.w);
    slide.height = static_cast<int16_t>(_dsc.header.h);
    slide.stride = slide.width;
    slide.area = {static_cast<int16_t>(at.x1), static_cast<int16_t>(at.y1), static_cast<int16_t>(kWidth),
                  static_cast<int16_t>(_height)};
    slide.start = static_cast<int16_t>(lv_obj_get_scroll_x(_strip));
    slide.column = static_cast<int16_t>(_columnW);
    slide.last = static_cast<int16_t>(last());
    _slidTo = driver->slideStrip(slide); // returns once the finger has lifted and the row has settled
    // The finger is gone: LVGL's own scroll and throw end, and the row takes the place the panel already shows.
    lv_indev_t *indev = lv_indev_get_act();
    if (indev != nullptr) {
        lv_indev_wait_release(indev);
        lv_indev_reset(indev, nullptr);
    }
    // LVGL has seen no touch while the driver slid, and drawing the buttons and the sheet's pictures now would keep the next
    // swipe waiting. The picture stays until the swipes are over, and a touch on it counts (onPress()).
    lv_disp_trig_activity(nullptr);
    _held = true;
    lv_async_call(
        [](void *p) {
            auto *self = static_cast<DrinksRow *>(p);
            lv_obj_scroll_to_x(self->_strip, self->_slidTo, LV_ANIM_OFF);
            if (self->_events.moved)
                self->_events.moved();
        },
        this);
    return true;
#else
    return false;
#endif
}

void DrinksRow::onPress(lv_event_code_t code) {
    // A touch while the row still settles lands on the picture, not on a button: the column under it is meant. The press
    // decides: the row may have settled and come back by the click.
    if (code == LV_EVENT_PRESSED)
        _pressOnPicture = !lv_obj_has_flag(_picture, LV_OBJ_FLAG_HIDDEN);
    const lv_indev_t *indev = lv_indev_get_act();
    if (!_pressOnPicture || indev == nullptr)
        return;
    if (code == LV_EVENT_CLICKED)
        _pressOnPicture = false;
    lv_point_t at;
    lv_indev_get_point(indev, &at);
    lv_area_t strip;
    lv_obj_get_coords(_strip, &strip);
    const int x = lv_obj_get_scroll_x(_strip) + at.x - strip.x1;
    if (_events.onPicture)
        _events.onPicture(x < 0 ? -1 : x / _columnW, x % _columnW, code);
}

void DrinksRow::onEvent(lv_event_t *e) {
    auto *self = static_cast<DrinksRow *>(lv_event_get_user_data(e));
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING || code == LV_EVENT_CLICKED) {
        if (code != LV_EVENT_PRESSING && self->_events.touched)
            self->_events.touched();
        self->onPress(code);
        return;
    }
    // Not the finger's scroll, though one may be down; or the row was hidden under the finger, as by a held flush that
    // starts. The driver must not draw over what shows now.
    if (self->_placing || !lv_obj_is_visible(self->_strip))
        return;
    if (self->_events.touched)
        self->_events.touched();
    if (code == LV_EVENT_SCROLL_BEGIN) {
        self->showPicture(true);
        self->slideByDriver();
    } else if (code == LV_EVENT_SCROLL_END) {
        self->settle(LV_ANIM_ON);
        if (lv_obj_get_scroll_x(self->_strip) % self->_columnW == 0 && !self->_held) // settled: the buttons again
            self->showPicture(false);
    }
    if (self->_events.moved)
        self->_events.moved();
}

#endif // GM_DRINKS
