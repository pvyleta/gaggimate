#ifndef DRINKS_WIDGETS_H
#define DRINKS_WIDGETS_H

#include "DrinksAssets.h"
#include <GroupView.h>
#include <GuardView.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <lvgl.h>
#include <vector>

// What the drinks screens share: their place on the screen, the cream, and small LVGL helpers.
namespace drinks_ui {

// Below upstream's status bar, which stays visible: its temperature, warnings, Wi-Fi and clock.
constexpr int kTop = 26;
constexpr int kWidth = 536;
constexpr int kHeight = 240 - kTop;
constexpr int kButtonD = 84;
// The four columns every drinks screen lines up on, and the buttons' centre line, in the screens' own coordinates.
constexpr int kColumnX[4] = {67, 201, 335, 469};
constexpr int kButtonY = 104 - kTop;

// A warm white: in 16-bit colour it stays apart from white (Petr asked for it a little creamier, 2026-12-25).
inline lv_color_t cream() { return lv_color_hex(0xFFEDD2); }
// The same cream darker, for the second line of a screen and for hints: no white or cold grey beside it (Petr, 2026-12-28).
inline lv_color_t creamMuted() { return lv_color_hex(0xB8AB97); }
inline lv_color_t creamHint() { return lv_color_hex(0x8C8273); }

// Whole degrees as every drinks screen shows them, so that 86.5 reads the same everywhere (half away from zero).
inline int wholeDegrees(float c) { return static_cast<int>(std::lround(c)); }

// Text too long for its place rolls through it, slowly enough to read. LVGL's own roll redraws its label on every
// frame, each label at its own moment; here one timer moves them all together, ten times a second.
namespace rolling_detail {
constexpr uint32_t kStepMs = 100;  // two pixels a step: 20 px a second, at half the redraws
constexpr uint32_t kHoldMs = 2000; // the text's beginning stays still this long at the start of each pass

struct Rolling {
    lv_obj_t *label;
    uint32_t startMs; // where the text starts: the moment it showed from its beginning
};

inline std::vector<Rolling> &labels() {
    static std::vector<Rolling> all;
    return all;
}

inline void step(lv_timer_t *) {
    const uint32_t now = lv_tick_get();
    for (Rolling &r : labels()) {
        lv_obj_t *l = r.label;
        lv_anim_del(l, nullptr); // LVGL restarts its own whenever the text or size changes
        auto *label = reinterpret_cast<lv_label_t *>(l);
        lv_coord_t offset = 0;
        if (lv_obj_is_visible(l)) {
            const lv_font_t *font = lv_obj_get_style_text_font(l, LV_PART_MAIN);
            lv_point_t size;
            lv_txt_get_size(&size, lv_label_get_text(l), font, lv_obj_get_style_text_letter_space(l, LV_PART_MAIN), 0,
                            LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            if (size.x > lv_obj_get_content_width(l)) {
                const uint32_t period = size.x + lv_font_get_glyph_width(font, ' ', ' ') * LV_LABEL_WAIT_CHAR_COUNT;
                const uint32_t passMs = kHoldMs + (period + 1) / 2 * kStepMs;
                const uint32_t t = (now - r.startMs) % passMs;
                if (t >= kHoldMs)
                    offset = -static_cast<lv_coord_t>(std::min<uint32_t>((t - kHoldMs) / kStepMs * 2, period));
            }
        }
        if (label->offset.x != offset) {
            label->offset.x = offset;
            lv_obj_invalidate(l);
        }
    }
}

inline void forget(lv_event_t *e) {
    auto &all = labels();
    lv_obj_t *gone = lv_event_get_target(e);
    all.erase(std::remove_if(all.begin(), all.end(), [gone](const Rolling &r) { return r.label == gone; }), all.end());
}
} // namespace rolling_detail

inline void rolling(lv_obj_t *l) {
    lv_label_set_long_mode(l, LV_LABEL_LONG_SCROLL_CIRCULAR); // draws the text a second time behind itself
    static lv_timer_t *timer = lv_timer_create(rolling_detail::step, rolling_detail::kStepMs, nullptr);
    (void)timer;
    rolling_detail::labels().push_back({l, lv_tick_get()});
    lv_obj_add_event_cb(l, rolling_detail::forget, LV_EVENT_DELETE, nullptr);
}

// From the text's beginning again: after it changed, so that the whole new text comes past.
inline void rollFromStart(lv_obj_t *l) {
    for (rolling_detail::Rolling &r : rolling_detail::labels())
        if (r.label == l)
            r.startMs = lv_tick_get();
}

inline lv_color_t mix(lv_color_t a, lv_color_t b, float f) {
    const uint8_t mixB = static_cast<uint8_t>(f * 255.0f + 0.5f);
    return lv_color_mix(b, a, mixB);
}

inline lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    return obj;
}

inline lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    return l;
}

inline void centreAt(lv_obj_t *obj, int x, int y) {
    lv_obj_align(obj, LV_ALIGN_TOP_LEFT, x - lv_obj_get_width(obj) / 2, y - lv_obj_get_height(obj) / 2);
}

inline lv_obj_t *circle(lv_obj_t *parent, int d, int x, int y) {
    lv_obj_t *c = plain(parent);
    lv_obj_set_size(c, d, d);
    lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(c, x - d / 2, y - d / 2);
    return c;
}

// Every LVGL setter redraws its object, even to the value it already has, and the screens update several times a second.
inline void setHidden(lv_obj_t *obj, bool hidden) {
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden)
        return;
    if (hidden)
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

inline bool setText(lv_obj_t *l, const char *text) {
    if (std::strcmp(lv_label_get_text(l), text) == 0)
        return false;
    lv_label_set_text(l, text);
    return true;
}

// The drinks as they show, without the sheet.
struct DrinksPicture {
    const void *pixels = nullptr; // null: none is at hand
    uint32_t version = 0;         // the same as long as the drinks look the same; 0: unknown
};

// For a change that the panel and LVGL's frame already show, after Driver::pullSheet() or slideSheet(): drawing it again would
// take about 130 ms on the display, with the touch unread. Only the status bar, which the driver leaves alone, is drawn again.
template <typename Change> void withoutRedraw(Change change) {
    lv_disp_t *disp = lv_disp_get_default();
    lv_disp_enable_invalidation(disp, false);
    change();
    lv_disp_enable_invalidation(disp, true);
    const lv_area_t bar{0, 0, kWidth - 1, kTop - 1};
    lv_obj_invalidate_area(lv_scr_act(), &bar);
}

inline void setY(lv_obj_t *obj, lv_coord_t y) {
    if (lv_obj_get_y(obj) != y)
        lv_obj_set_y(obj, y);
}

// What runs, shown at the last column's button: a ring around it that fills towards the target, and under it a pill
// that names it, both in the activity's colour (Petr's pick, 2026-12-24).
// Between the boiler's target and a warm group head (#380): brewing is allowed, after a question. In the status bar,
// in one place on the drinks and the brew screen, as the bar's other states.
constexpr int kGroupHintX = 188; // the bar's free part, between the temperature and the arrow
constexpr int kDownArrowX = 306; // the sheet's arrow while the hint shows, further right where the hint needs it
constexpr int kDownArrowW = 14;
constexpr int kHintGap = 8;
constexpr int kNoWarningRight = 66; // the end of a three-digit temperature
constexpr int kNoIconLeft = 327;    // the first of three icons before the clock
inline lv_obj_t *groupHint() {
    lv_obj_t *l = label(lv_layer_top(), &drinks_font_text_16, lv_color_hex(0xFFB054));
    rolling(l);
    lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
    return l;
}

// Keeps the hint between the last warning and the arrow, and rolls a text longer than that. The warnings and the icons
// are given by one child of their rows, which are laid out only on the screen that shows.
inline void placeGroupHint(lv_obj_t *l, const lv_obj_t *warning, const lv_obj_t *icon) {
    int left = kNoWarningRight, right = kNoIconLeft;
    const auto eachShown = [](const lv_obj_t *child, const auto &use) {
        const lv_obj_t *row = child != nullptr ? lv_obj_get_parent(child) : nullptr;
        for (uint32_t i = 0; row != nullptr && i < lv_obj_get_child_cnt(row); i++) {
            const lv_obj_t *o = lv_obj_get_child(row, static_cast<int32_t>(i));
            if (!lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) && lv_obj_get_width(o) > 0)
                use(o->coords);
        }
    };
    eachShown(warning, [&](const lv_area_t &a) { left = std::max<int>(left, a.x2); });
    int first = kWidth;
    eachShown(icon, [&](const lv_area_t &a) { first = std::min<int>(first, a.x1); });
    if (first < kWidth)
        right = first;
    left += kHintGap;
    right -= kHintGap + kDownArrowW + kHintGap;
    lv_point_t size;
    lv_txt_get_size(&size, lv_label_get_text(l), lv_obj_get_style_text_font(l, LV_PART_MAIN),
                    lv_obj_get_style_text_letter_space(l, LV_PART_MAIN), 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int width = std::max(1, std::min<int>(size.x, right - left));
    const int x = std::clamp(kGroupHintX - width / 2, left, std::max(left, right - width));
    if (lv_obj_get_style_width(l, LV_PART_MAIN) != width)
        lv_obj_set_width(l, width);
    if (lv_obj_get_style_x(l, LV_PART_MAIN) != x)
        lv_obj_set_x(l, x);
    setY(l, (kTop - size.y) / 2);
}

// The middle of the sheet's arrow beside the hint.
inline int groupHintArrowX(const lv_obj_t *l) {
    const int end = lv_obj_get_style_x(l, LV_PART_MAIN) + lv_obj_get_style_width(l, LV_PART_MAIN);
    return std::max(kDownArrowX, end + kHintGap + kDownArrowW / 2);
}

// Words and colours the hint, and returns whether it has anything to say. Amber: no shot yet. Green: a shot is
// possible and only the group still warms (Petr, 2026-12-28).
inline bool setGroupHint(lv_obj_t *l, const guard_view::GuardView &boiler, const group_view::GroupView &group,
                         const lv_obj_t *warning, const lv_obj_t *icon) {
    const bool canBrew = !group.held && !boiler.tooHot && boiler.nearTarget;
    char buf[32];
    const char *text = guard_view::statusText(boiler, buf, sizeof(buf));
    const bool green = text == nullptr && canBrew;
    if (text == nullptr)
        text = group_view::statusText(group, canBrew, buf, sizeof(buf));
    if (text == nullptr)
        text = guard_view::offTargetText(boiler, buf, sizeof(buf));
    if (text == nullptr)
        return false;
    const lv_color_t colour = lv_color_hex(green ? 0x8FD07C : 0xFFB054);
    if (lv_obj_get_style_text_color(l, LV_PART_MAIN).full != colour.full)
        lv_obj_set_style_text_color(l, colour, 0);
    if (setText(l, text))
        rollFromStart(l);
    placeGroupHint(l, warning, icon);
    return true;
}

namespace activity {
inline lv_color_t brewing() { return lv_color_hex(0x965C30); }
inline lv_color_t grinding() { return lv_color_hex(0x787068); }
inline lv_color_t steaming() { return lv_color_hex(0x6080AA); }
} // namespace activity

class ActivityBadge {
  public:
    // Around the button of diameter d at (x, y), the pill's middle at pillY; in the parent's coordinates.
    void build(lv_obj_t *parent, int d, int x, int y, int pillY, const lv_font_t *font) {
        _ring = lv_arc_create(parent);
        lv_obj_remove_style_all(_ring);
        lv_obj_clear_flag(_ring, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(_ring, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
        const int rd = d + 2 * (kGap + kRingW);
        lv_obj_set_size(_ring, rd, rd);
        lv_obj_set_pos(_ring, x - rd / 2, y - rd / 2);
        lv_arc_set_rotation(_ring, 270);
        lv_arc_set_bg_angles(_ring, 0, 360);
        lv_arc_set_range(_ring, 0, kSteps);
        lv_obj_set_style_arc_width(_ring, kRingW, LV_PART_MAIN);
        lv_obj_set_style_arc_width(_ring, kRingW, LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(_ring, true, LV_PART_INDICATOR);
        lv_obj_set_style_arc_opa(_ring, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_arc_opa(_ring, LV_OPA_COVER, LV_PART_INDICATOR);
        _pill = plain(parent);
        lv_obj_set_style_radius(_pill, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(_pill, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_hor(_pill, 14, 0);
        lv_obj_set_style_pad_ver(_pill, 3, 0);
        lv_obj_set_size(_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        _text = label(_pill, font, cream());
        _x = x;
        _pillY = pillY;
        hide();
    }

    // progress from 0 to 1, or below 0 when there is no target: the ring stays whole.
    void show(const char *word, lv_color_t colour, float progress) {
        const int value = progress < 0.0f ? kSteps : static_cast<int>(std::min(progress, 1.0f) * kSteps + 0.5f);
        if (lv_color_to32(colour) != lv_color_to32(_colour) || _hidden) {
            _colour = colour;
            lv_obj_set_style_arc_color(_ring, mix(colour, lv_color_black(), 0.55f), LV_PART_MAIN);
            lv_obj_set_style_arc_color(_ring, mix(colour, cream(), 0.25f), LV_PART_INDICATOR);
            lv_obj_set_style_bg_color(_pill, colour, 0);
        }
        if (lv_arc_get_value(_ring) != value)
            lv_arc_set_value(_ring, value);
        if (setText(_text, word) || _hidden) {
            lv_obj_update_layout(_pill);
            centreAt(_pill, _x, _pillY);
        }
        if (_hidden) {
            _hidden = false;
            setHidden(_ring, false);
            setHidden(_pill, false);
        }
    }

    void hide() {
        _hidden = true;
        setHidden(_ring, true);
        setHidden(_pill, true);
    }

    bool shown() const { return !_hidden; }

  private:
    static constexpr int kGap = 3;
    static constexpr int kRingW = 6;
    static constexpr int kSteps = 200; // the ring moves in these steps: few redraws
    lv_obj_t *_ring = nullptr;
    lv_obj_t *_pill = nullptr;
    lv_obj_t *_text = nullptr;
    lv_color_t _colour = lv_color_black();
    int _x = 0;
    int _pillY = 0;
    bool _hidden = false;
};

// A vertical gradient multiplied over what is drawn under it: white becomes the gradient, black stays black. Drawn
// here, a pixel at a time, rather than by LVGL's multiply blend: 16-bit colour has only some 4 to 8 shades of red over
// a number's height, and LVGL's gradient steps between them in bands. An ordered dither, tied to the screen's rows and
// columns, spreads each step over the rows around it. (LVGL 8's own dither loses a vertical gradient.)
class Tint {
  public:
    void create(lv_obj_t *parent) {
        _obj = plain(parent);
        lv_obj_clear_flag(_obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(_obj, onDraw, LV_EVENT_DRAW_MAIN, this);
    }
    lv_obj_t *obj() const { return _obj; }
    // True when the colours changed (and the tint is redrawn).
    bool set(lv_color_t top, lv_color_t bottom) {
        const uint32_t t = lv_color_to32(top) & 0xFFFFFF, b = lv_color_to32(bottom) & 0xFFFFFF;
        if (t == _top && b == _bottom)
            return false;
        _top = t;
        _bottom = b;
        lv_obj_invalidate(_obj);
        return true;
    }

  private:
    static void onDraw(lv_event_t *e) {
        auto *self = static_cast<Tint *>(lv_event_get_user_data(e));
        lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
        lv_area_t coords, clip;
        lv_obj_get_coords(self->_obj, &coords);
        if (_lv_area_intersect(&clip, ctx->clip_area, &coords))
            self->draw(static_cast<lv_color_t *>(ctx->buf), *ctx->buf_area, coords, clip);
    }

    void draw(lv_color_t *buf, const lv_area_t &bufArea, const lv_area_t &coords, const lv_area_t &clip) const {
        static constexpr uint8_t kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        const int stride = lv_area_get_width(&bufArea);
        const int span = std::max(1, static_cast<int>(lv_area_get_height(&coords)) - 1);
        for (int y = clip.y1; y <= clip.y2; y++) {
            const int d = y - coords.y1;
            // The row's tint in 1/65536ths of a whole, per channel: an exact 8-bit gradient, not a 16-bit one.
            uint32_t f[3];
            for (int c = 0; c < 3; c++) {
                const int from = (_top >> (16 - 8 * c)) & 0xFF, to = (_bottom >> (16 - 8 * c)) & 0xFF;
                f[c] = static_cast<uint32_t>((from * (span - d) + to * d) * 65536LL / (span * 255LL));
            }
            lv_color_t *row = buf + (y - bufArea.y1) * stride - bufArea.x1;
            const uint8_t *bayer = kBayer[y & 3];
            for (int x = clip.x1; x <= clip.x2; x++) {
                lv_color_t &px = row[x];
                const uint32_t t = bayer[x & 3];
#if LV_COLOR_DEPTH == 16
                if (px.full == 0)
                    continue;
                // In 1/16ths of the channel's levels; the dither adds one where the rest is above the threshold.
                const uint32_t r = px.ch.red * f[0] >> 12, g = px.ch.green * f[1] >> 12, b = px.ch.blue * f[2] >> 12;
                px.ch.red = (r >> 4) + ((r & 15) > t ? 1 : 0);
                px.ch.green = (g >> 4) + ((g & 15) > t ? 1 : 0);
                px.ch.blue = (b >> 4) + ((b & 15) > t ? 1 : 0);
#else
                (void)t;
                const uint32_t c = lv_color_to32(px);
                px = lv_color_make(((c >> 16) & 0xFF) * f[0] >> 16, ((c >> 8) & 0xFF) * f[1] >> 16, (c & 0xFF) * f[2] >> 16);
#endif
            }
        }
    }

    lv_obj_t *_obj = nullptr;
    uint32_t _top = 0xFFFFFF;
    uint32_t _bottom = 0xFFFFFF;
};

// Water risen to a level behind a screen's texts, as the coffee rises in a shot: a vertical gradient from the level
// down, dithered as Tint is, under a lighter line for the surface. Created first among its parent's children, so that
// everything else draws over it.
class Rising {
  public:
    void create(lv_obj_t *parent, uint32_t topRgb, uint32_t bottomRgb, uint32_t surfaceRgb) {
        _top = topRgb;
        _bottom = bottomRgb;
        _surface = surfaceRgb;
        _obj = plain(parent);
        lv_obj_set_size(_obj, lv_pct(100), lv_pct(100));
        lv_obj_clear_flag(_obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_move_background(_obj);
        lv_obj_add_event_cb(_obj, onDraw, LV_EVENT_DRAW_MAIN, this);
    }
    lv_obj_t *obj() const { return _obj; }
    // 0 is empty, 1 full; redrawn only when the surface moves by a row.
    void set(float fraction) {
        lv_obj_update_layout(_obj);
        const int h = lv_obj_get_height(_obj);
        const int y = h - static_cast<int>(std::lround(std::max(0.0f, std::min(fraction, 1.0f)) * h));
        if (y == _level)
            return;
        lv_area_t a;
        lv_obj_get_coords(_obj, &a);
        // The gradient is tied to the screen's rows, so only the rows the surface passed change.
        lv_area_t dirty = a;
        dirty.y1 = a.y1 + std::max(0, std::min(y, _level) - kSurfacePx);
        dirty.y2 = std::min<lv_coord_t>(a.y2, a.y1 + std::max(y, std::min(_level, h)) + kSurfacePx);
        _level = y;
        lv_obj_invalidate_area(_obj, &dirty);
    }

  private:
    static constexpr int kSurfacePx = 3;

    static void onDraw(lv_event_t *e) {
        auto *self = static_cast<Rising *>(lv_event_get_user_data(e));
        lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
        lv_area_t coords, clip;
        lv_obj_get_coords(self->_obj, &coords);
        coords.y1 += self->_level;
        if (coords.y1 <= coords.y2 && _lv_area_intersect(&clip, ctx->clip_area, &coords))
            self->draw(static_cast<lv_color_t *>(ctx->buf), *ctx->buf_area, clip);
    }

    void draw(lv_color_t *buf, const lv_area_t &bufArea, const lv_area_t &clip) const {
        static constexpr uint8_t kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        lv_area_t coords;
        lv_obj_get_coords(_obj, &coords);
        const int stride = lv_area_get_width(&bufArea);
        const int span = std::max(1, static_cast<int>(lv_area_get_height(&coords)) - 1);
        const int surface = coords.y1 + _level;
        for (int y = clip.y1; y <= clip.y2; y++) {
            lv_color_t pattern[4];
            const int d = y - coords.y1;
            for (int k = 0; k < 4; k++) {
                const uint32_t t = kBayer[y & 3][k];
                uint8_t ch[3];
                for (int c = 0; c < 3; c++) {
                    const int shift = 16 - 8 * c;
                    const int from = (_top >> shift) & 0xFF, to = (_bottom >> shift) & 0xFF;
                    if (y - surface < kSurfacePx) {
                        ch[c] = (_surface >> shift) & 0xFF;
                        continue;
                    }
                    const int levels = LV_COLOR_DEPTH == 16 ? (c == 1 ? 63 : 31) : 255;
                    const int64_t v16 =
                        (from * static_cast<int64_t>(span - d) + to * static_cast<int64_t>(d)) * levels * 16 / (span * 255LL);
                    const int v = static_cast<int>(std::min<int64_t>(v16 / 16 + ((v16 % 16) > t ? 1 : 0), levels));
                    ch[c] = static_cast<uint8_t>(v * 255 / levels);
                }
                pattern[k] = lv_color_make(ch[0], ch[1], ch[2]);
            }
            lv_color_t *row = buf + (y - bufArea.y1) * stride - bufArea.x1;
            for (int x = clip.x1; x <= clip.x2; x++)
                row[x] = pattern[x & 3];
        }
    }

    lv_obj_t *_obj = nullptr;
    uint32_t _top = 0, _bottom = 0, _surface = 0;
    int _level = 1 << 20; // below the bottom: empty
};

// A program's steps along one line, each as long as its time, with gaps between: those done in cream, the current one
// filling. Drawn in one object, however many steps there are.
class Segments {
  public:
    void create(lv_obj_t *parent, int x, int y, int w) {
        _obj = plain(parent);
        lv_obj_set_size(_obj, w, kHeight);
        lv_obj_set_pos(_obj, x, y - kHeight / 2);
        lv_obj_clear_flag(_obj, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(_obj, onDraw, LV_EVENT_DRAW_MAIN, this);
    }
    lv_obj_t *obj() const { return _obj; }
    // The steps' lengths in seconds; the current one and how far it is, 0 to 1.
    void set(const std::vector<float> &lengths, size_t current, float part) {
        part = std::max(0.0f, std::min(part, 1.0f));
        const int partPx = static_cast<int>(part * 64.0f);
        if (lengths == _lengths && current == _current && partPx == _partPx)
            return;
        _lengths = lengths;
        _current = current;
        _part = part;
        _partPx = partPx;
        lv_obj_invalidate(_obj);
    }

  private:
    static constexpr int kHeight = 6;
    static constexpr int kGap = 3;

    static void onDraw(lv_event_t *e) {
        auto *self = static_cast<Segments *>(lv_event_get_user_data(e));
        lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
        lv_area_t a;
        lv_obj_get_coords(self->_obj, &a);
        float sum = 0.0f;
        for (float l : self->_lengths)
            sum += l;
        const int n = static_cast<int>(self->_lengths.size());
        const int span = lv_area_get_width(&a) - kGap * (n - 1);
        if (n == 0 || sum <= 0.0f || span <= n)
            return;
        lv_draw_rect_dsc_t track, done;
        lv_draw_rect_dsc_init(&track);
        track.radius = kHeight / 2;
        track.bg_color = lv_color_hex(0x50545C);
        done = track;
        done.bg_color = cream();
        float x = a.x1;
        for (int i = 0; i < n; i++) {
            const float w = std::max(2.0f, span * self->_lengths[i] / sum);
            lv_area_t r{static_cast<lv_coord_t>(x), a.y1, static_cast<lv_coord_t>(x + w - 1), a.y2};
            lv_draw_rect(ctx, &track, &r);
            const float f = i < static_cast<int>(self->_current)    ? 1.0f
                            : i == static_cast<int>(self->_current) ? self->_part
                                                                    : 0.0f;
            if (f > 0.0f) {
                r.x2 = static_cast<lv_coord_t>(x + std::max<float>(kHeight, w * f) - 1);
                lv_draw_rect(ctx, &done, &r);
            }
            x += w + kGap;
        }
    }

    lv_obj_t *_obj = nullptr;
    std::vector<float> _lengths;
    size_t _current = 0;
    float _part = 0.0f;
    int _partPx = -1;
};

} // namespace drinks_ui

#endif // DRINKS_WIDGETS_H
