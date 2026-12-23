#include "DrinksHistory.h"

#include "DrinksAssets.h"
#include "DrinksGraph.h"
#include "DrinksWidgets.h"

#include <LittleFS.h>
#include <SD_MMC.h>
#include <cstdio>
#include <ctime>
#include <display/core/Controller.h>

namespace {

using namespace drinks_ui;

// Enough for a glance back over the last days; the web UI has the rest.
constexpr size_t kMaxShots = 20;
// Index entries read from the end: deleted and unfinished ones are skipped, so read more than are shown.
constexpr size_t kTailEntries = 64;
constexpr int kRowH = 44;
// The menu's bottom row has settings on the left and standby on the right; the history button sits between them.
constexpr int kMenuButtonX = 268;
constexpr int kMenuButtonY = 205;

const lv_color_t kCream = cream();
const lv_color_t kMuted = lv_color_hex(0x8A8F99);
const lv_color_t kRowBg = lv_color_hex(0x161A22);

// The shot history plugin's files are on the SD card when there is one, as the plugin picks them.
fs::FS &historyFs(Controller *controller) {
    if (controller->isSDCard())
        return SD_MMC;
    return LittleFS;
}

bool readFile(fs::FS &fs, const char *path, size_t offset, size_t length, std::vector<uint8_t> &out) {
    File f = fs.open(path, "r");
    if (!f)
        return false;
    const size_t size = f.size();
    if (offset > size) {
        f.close();
        return false;
    }
    length = std::min(length, size - offset);
    out.resize(length);
    const bool ok = f.seek(offset) && f.read(out.data(), length) == length;
    f.close();
    return ok;
}

} // namespace

DrinksHistory::DrinksHistory(Controller *controller) : _controller(controller) {}

void DrinksHistory::init() {
    _root = plain(lv_layer_top());
    lv_obj_set_size(_root, kWidth, kHeight);
    lv_obj_set_pos(_root, 0, kTop);
    lv_obj_set_style_bg_color(_root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(_root, LV_OPA_COVER, 0);
    lv_obj_add_flag(_root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);

    lv_obj_t *back = plain(_root);
    lv_obj_set_size(back, 90, 32);
    lv_obj_set_pos(back, 4, 0);
    lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(back, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(back, onBack, LV_EVENT_CLICKED, this);
    lv_obj_t *backText = label(back, &lv_font_montserrat_16, kCream);
    lv_label_set_text(backText, LV_SYMBOL_LEFT " Menu");
    lv_obj_align(backText, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t *title = label(_root, &drinks_font_text_16, kCream);
    lv_label_set_text(title, "Shot history");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 8);

    _list = plain(_root);
    lv_obj_set_size(_list, kWidth - 24, kHeight - 40);
    lv_obj_set_pos(_list, 12, 36);
    lv_obj_add_flag(_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(_list, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_set_scroll_dir(_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(_list, 6, 0);

    _empty = label(_root, &drinks_font_text_14, kMuted);
    lv_label_set_text(_empty, "No shots yet");
    lv_obj_align(_empty, LV_ALIGN_CENTER, 0, 10);

    _graph = new DrinksGraph(_root, [this] { _graph->hide(); });
    lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
}

void DrinksHistory::loop(ScreensEnum current) {
    if (_root == nullptr)
        return;
    lv_obj_t *menu = objects.menu_screen_new;
    if (_menuButton == nullptr && menu != nullptr) {
        _menuButton = plain(menu);
        lv_obj_set_size(_menuButton, 132, 40);
        lv_obj_set_pos(_menuButton, kMenuButtonX - 66, kMenuButtonY - 20);
        lv_obj_set_style_radius(_menuButton, 20, 0);
        lv_obj_set_style_border_width(_menuButton, 2, 0);
        lv_obj_set_style_border_color(_menuButton, kCream, 0);
        lv_obj_add_flag(_menuButton, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(_menuButton, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_add_event_cb(_menuButton, onMenuButton, LV_EVENT_CLICKED, this);
        // The menu screen can be rebuilt; build the button again then.
        lv_obj_add_event_cb(_menuButton, onMenuButtonDeleted, LV_EVENT_DELETE, this);
        lv_obj_t *text = label(_menuButton, &drinks_font_text_14, kCream);
        lv_label_set_text(text, "Shot history");
        lv_obj_center(text);
    }
    if (_visible && current != SCREEN_ID_MENU_SCREEN_NEW)
        close();
}

void DrinksHistory::open() {
    load();
    rebuildList();
    _graph->hide();
    _visible = true;
    lv_obj_clear_flag(_root, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(_root);
}

void DrinksHistory::close() {
    _visible = false;
    lv_obj_add_flag(_root, LV_OBJ_FLAG_HIDDEN);
    _shots.clear();
    lv_obj_clean(_list);
}

void DrinksHistory::load() {
    _shots.clear();
    fs::FS &fs = historyFs(_controller);
    std::vector<uint8_t> bytes;
    ShotIndexHeader header;
    if (!readFile(fs, "/h/index.bin", 0, sizeof(header), bytes) || !shot_log::readIndexHeader(bytes.data(), bytes.size(), header))
        return;
    const size_t count = std::min<size_t>(header.entryCount, kTailEntries);
    const size_t offset = SHOT_INDEX_HEADER_SIZE + (header.entryCount - count) * SHOT_INDEX_ENTRY_SIZE;
    if (!readFile(fs, "/h/index.bin", offset, count * SHOT_INDEX_ENTRY_SIZE, bytes))
        return;
    _shots = shot_log::shotsFromEntries(bytes.data(), bytes.size() / SHOT_INDEX_ENTRY_SIZE, kMaxShots);
}

void DrinksHistory::rebuildList() {
    lv_obj_clean(_list);
    const uint32_t now = static_cast<uint32_t>(std::time(nullptr));
    for (size_t i = 0; i < _shots.size(); i++) {
        const shot_log::Shot &shot = _shots[i];
        lv_obj_t *row = plain(_list);
        lv_obj_set_size(row, lv_pct(100), kRowH);
        lv_obj_set_style_radius(row, 10, 0);
        lv_obj_set_style_bg_color(row, kRowBg, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_set_user_data(row, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        lv_obj_add_event_cb(row, onRow, LV_EVENT_CLICKED, this);

        lv_obj_t *name = label(row, &drinks_font_text_16, kCream);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_width(name, 200);
        lv_obj_set_height(name, lv_font_get_line_height(&drinks_font_text_16));
        lv_label_set_text(name, shot.profile.c_str());
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 14, 0);

        char buf[48];
        std::snprintf(buf, sizeof(buf), "%.1f g \xC2\xB7 %lu s", shot.weight, static_cast<unsigned long>(shot.durationMs / 1000));
        lv_obj_t *numbers = label(row, &drinks_font_text_14, kCream);
        lv_label_set_text(numbers, buf);
        lv_obj_align(numbers, LV_ALIGN_LEFT_MID, 230, 0);

        lv_obj_t *when = label(row, &drinks_font_text_14, kMuted);
        lv_label_set_text(when, shot_log::ago(shot.timestamp, now).c_str());
        lv_obj_align(when, LV_ALIGN_RIGHT_MID, -14, 0);
    }
    if (_shots.empty()) {
        lv_obj_clear_flag(_empty, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(_empty, LV_OBJ_FLAG_HIDDEN);
    }
}

void DrinksHistory::showShot(size_t index) {
    if (index >= _shots.size())
        return;
    const shot_log::Shot &shot = _shots[index];
    char path[24];
    std::snprintf(path, sizeof(path), "/h/%06lu.slog", static_cast<unsigned long>(shot.id));
    std::vector<uint8_t> bytes;
    shot_trace::Trace trace;
    trace.start();
    // A file this build cannot read still opens the graph, empty, rather than doing nothing.
    if (readFile(historyFs(_controller), path, 0, SIZE_MAX, bytes))
        shot_log::readTrace(bytes.data(), bytes.size(), trace);
    char title[96];
    std::snprintf(title, sizeof(title), "%s \xC2\xB7 %lu s \xC2\xB7 %.1f g", shot.profile.c_str(),
                  static_cast<unsigned long>(shot.durationMs / 1000), shot.weight);
    _graph->show(title, trace);
}

void DrinksHistory::onMenuButton(lv_event_t *e) { static_cast<DrinksHistory *>(lv_event_get_user_data(e))->open(); }

void DrinksHistory::onMenuButtonDeleted(lv_event_t *e) {
    static_cast<DrinksHistory *>(lv_event_get_user_data(e))->_menuButton = nullptr;
}

void DrinksHistory::onBack(lv_event_t *e) { static_cast<DrinksHistory *>(lv_event_get_user_data(e))->close(); }

void DrinksHistory::onRow(lv_event_t *e) {
    auto *self = static_cast<DrinksHistory *>(lv_event_get_user_data(e));
    lv_obj_t *row = lv_event_get_current_target(e);
    self->showShot(static_cast<size_t>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(row))));
}
