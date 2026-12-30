#ifdef GM_REMOTE_SCREEN

#include "RemoteScreen.h"
#include "RemoteScreenParts.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <lvgl.h>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <version.h>
#ifndef GAGGIMATE_SIM
#include <esp_ota_ops.h>
#endif

namespace remote_screen {
namespace {

// A frame, as the web server hands it out. The server's task reads it while LVGL's task may already take the next one,
// so the two share the buffers and nothing is copied.
struct Frame {
    uint32_t id = 0;
    uint32_t at = 0;
    bool drawn = false; // false: LVGL drew no frame; the texts are of the objects as they stand
    std::shared_ptr<std::string> ui;
    std::shared_ptr<std::vector<uint8_t>> picture;
};

constexpr uint32_t POLL_MS = 30;
constexpr uint32_t KEEP_PICTURE_MS = 60000; // then the picture's quarter megabyte goes back

std::mutex lock;                // guards `latest`
Frame latest;                   // the last frame taken
std::atomic<uint32_t> asked{0}; // the newest id a caller was given

// LVGL's task only, from here on.
Frame next;
void (*drawTo)(lv_disp_drv_t *, const lv_area_t *, lv_color_t *) = nullptr; // the driver's flush while ours stands in

Touch touchOf = nullptr; // the driver's

const char *typeOf(const lv_obj_t *obj) {
    if (lv_obj_check_type(obj, &lv_label_class))
        return "label";
    if (lv_obj_check_type(obj, &lv_img_class))
        return "img";
#if LV_USE_BTN
    if (lv_obj_check_type(obj, &lv_btn_class))
        return "btn";
#endif
#if LV_USE_BAR
    if (lv_obj_check_type(obj, &lv_bar_class))
        return "bar";
#endif
#if LV_USE_ARC
    if (lv_obj_check_type(obj, &lv_arc_class))
        return "arc";
#endif
#if LV_USE_SWITCH
    if (lv_obj_check_type(obj, &lv_switch_class))
        return "switch";
#endif
    return "obj";
}

void number(std::string &out, const char *name, int value) {
    out += ",\"";
    out += name;
    out += "\":";
    out += std::to_string(value);
}

// The object and what is on it, in the order LVGL draws them: a later line is drawn over an earlier one. Listed are the
// texts, what answers a press and what hides the things under it; `opa` is how opaque the parents leave it (0 to 255).
void describe(std::string &out, lv_obj_t *obj, const char *layer, int depth, int opa) {
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN))
        return;
    opa = opa * lv_obj_get_style_opa(obj, LV_PART_MAIN) / 255;
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    const char *type = typeOf(obj);
    const bool label = strcmp(type, "label") == 0;
    const bool pressed =
        lv_obj_has_flag(obj, LV_OBJ_FLAG_CLICKABLE) && obj->spec_attr != nullptr && obj->spec_attr->event_dsc_cnt > 0;
    const bool covers = opa * lv_obj_get_style_bg_opa(obj, LV_PART_MAIN) / 255 >= 250;
    const bool valued = strcmp(type, "bar") == 0 || strcmp(type, "arc") == 0 || strcmp(type, "switch") == 0;
    const lv_area_t panel{0, 0, static_cast<lv_coord_t>(lv_disp_get_hor_res(nullptr) - 1),
                          static_cast<lv_coord_t>(lv_disp_get_ver_res(nullptr) - 1)};
    // LVGL's visible area has the room for a shadow around the object: what counts here is its part on the panel.
    if (opa > 0 && (label || pressed || covers || valued || strcmp(type, "img") == 0) && lv_obj_area_is_visible(obj, &area) &&
        _lv_area_intersect(&area, &area, &panel)) {
        out += out.back() == '[' ? "\n{\"layer\":\"" : ",\n{\"layer\":\"";
        out += layer;
        out += "\",\"type\":\"";
        out += type;
        out += '"';
        number(out, "d", depth);
        number(out, "x", area.x1);
        number(out, "y", area.y1);
        number(out, "w", lv_area_get_width(&area));
        number(out, "h", lv_area_get_height(&area));
        if (opa < 255)
            number(out, "opa", opa);
        if (label) {
            const int textOpa = opa * lv_obj_get_style_text_opa(obj, LV_PART_MAIN) / 255;
            if (textOpa != opa)
                number(out, "textOpa", textOpa);
            out += ",\"text\":\"";
            jsonEscape(out, lv_label_get_text(obj));
            out += '"';
        }
        if (pressed)
            out += ",\"press\":true";
        if (covers)
            out += ",\"covers\":true";
        if (lv_obj_has_state(obj, LV_STATE_DISABLED))
            out += ",\"disabled\":true";
        if (lv_obj_has_state(obj, LV_STATE_CHECKED))
            out += ",\"checked\":true";
#if LV_USE_BAR
        if (strcmp(type, "bar") == 0)
            number(out, "value", lv_bar_get_value(obj));
#endif
#if LV_USE_ARC
        if (strcmp(type, "arc") == 0)
            number(out, "value", lv_arc_get_value(obj));
#endif
        out += '}';
    }
    const uint32_t children = lv_obj_get_child_cnt(obj);
    for (uint32_t i = 0; i < children; i++)
        describe(out, lv_obj_get_child(obj, static_cast<int32_t>(i)), layer, depth + 1, opa);
}

// Everything on the panel, as the JSON list of objects.
void describeObjects(std::string &out) {
    lv_disp_t *disp = lv_disp_get_default();
    out += '[';
    describe(out, lv_disp_get_scr_act(disp), "screen", 0, 255);
    describe(out, lv_disp_get_layer_top(disp), "top", 0, 255);
    describe(out, lv_disp_get_layer_sys(disp), "sys", 0, 255);
    out += "\n]";
}

std::string frameHead(uint32_t ms) {
    return "\"ms\":" + std::to_string(ms) + ",\"width\":" + std::to_string(lv_disp_get_hor_res(nullptr)) +
           ",\"height\":" + std::to_string(lv_disp_get_ver_res(nullptr)) + ",\"objects\":";
}

std::shared_ptr<std::string> describeScreen(uint32_t id) {
    auto out = std::make_shared<std::string>();
    out->reserve(16384);
    *out += "{\"id\":" + std::to_string(id) + "," + frameHead(millis());
    describeObjects(*out);
    *out += "}\n";
    return out;
}

// The recorder: what every frame showed while it runs, so that a test sees a screen that was there for one frame only.
// A frame that shows the same as the one before is not kept.
struct Recorded {
    uint32_t ms;
    std::string objects;
};
constexpr uint32_t RECORD_LONGEST_MS = 15000;
constexpr size_t RECORD_FRAMES = 64;
constexpr size_t RECORD_BYTES = 512 * 1024;

std::atomic<uint32_t> recordAsked{0}; // for how long a caller wants a recording, until LVGL's task takes it
std::atomic<bool> recording{false};
std::vector<Recorded> recorded; // guarded by `lock`
size_t recordedBytes = 0;       // LVGL's task only
uint32_t recordUntil = 0;
void (*monitorOf)(lv_disp_drv_t *, uint32_t, uint32_t) = nullptr; // the driver's own, called after ours

void recordFrame() {
    std::string objects;
    objects.reserve(8192);
    describeObjects(objects);
    const std::lock_guard<std::mutex> hold(lock);
    if (!recorded.empty() && recorded.back().objects == objects)
        return;
    recordedBytes += objects.size();
    recorded.push_back({static_cast<uint32_t>(millis()), std::move(objects)});
    if (recorded.size() >= RECORD_FRAMES || recordedBytes >= RECORD_BYTES)
        recording = false;
}

// LVGL calls this when it has drawn a frame, back at the top of its drawing and not deep inside it.
void frameDrawn(lv_disp_drv_t *drv, uint32_t time, uint32_t pixels) {
    if (recording) {
        if (static_cast<int32_t>(millis() - recordUntil) >= 0)
            recording = false;
        else
            recordFrame();
    }
    if (monitorOf != nullptr)
        monitorOf(drv, time, pixels);
}

void copyRows(std::vector<uint8_t> &bmp, int width, const lv_area_t &area, const lv_color_t *from, int fromWidth) {
    const size_t stride = bmpStride(width);
    for (int y = area.y1; y <= area.y2; y++, from += fromWidth)
        memcpy(bmp.data() + BMP_HEADER + stride * static_cast<size_t>(y) + static_cast<size_t>(area.x1) * 2, from,
               static_cast<size_t>(lv_area_get_width(&area)) * sizeof(lv_color_t));
}

// In the driver's place for one frame: keeps what goes to the panel, then lets the driver send it.
void keepFrame(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *pixels) {
    const bool last = lv_disp_flush_is_last(drv);
    const int width = drv->hor_res;
    if (!drv->direct_mode) {
        copyRows(*next.picture, width, *area, pixels, lv_area_get_width(area));
    } else if (last) { // the driver gets the whole frame's buffer every time; the last time it is complete
        const lv_area_t whole{0, 0, static_cast<lv_coord_t>(width - 1), static_cast<lv_coord_t>(drv->ver_res - 1)};
        copyRows(*next.picture, width, whole, pixels, width);
    }
    next.drawn = next.drawn || last;
    drawTo(drv, area, pixels);
}

// Takes a frame when one is asked for. The frame is drawn at once, here, and the texts are read right after it: drawing
// first moves the animations on and lays the objects out, so both show the same moment, and no other code runs between
// the two. Reading the objects stays out of the drawing itself: that runs deep in the task's small stack.
void poll(lv_timer_t *) {
    lv_disp_t *disp = lv_disp_get_default();
    if (disp == nullptr)
        return;
    uint32_t ms = 0;
    {
        // Under the lock the GET takes, so that it never sees neither a recording asked for nor one running.
        const std::lock_guard<std::mutex> hold(lock);
        ms = recordAsked.exchange(0);
        if (ms != 0) {
            recorded.clear();
            recordedBytes = 0;
            recordUntil = millis() + std::min(ms, RECORD_LONGEST_MS);
            recording = true;
        }
    }
    if (ms != 0) {
        recordFrame(); // what shows as it starts
    } else if (recording && static_cast<int32_t>(millis() - recordUntil) >= 0) {
        recording = false; // no frame came to end it
    }
    const uint32_t id = asked.load();
    {
        const std::lock_guard<std::mutex> hold(lock);
        if (latest.picture && millis() - latest.at > KEEP_PICTURE_MS)
            latest.picture.reset();
        if (id == latest.id)
            return;
    }
    next = Frame();
    next.id = id;
    const int width = lv_disp_get_hor_res(disp);
    const int height = lv_disp_get_ver_res(disp);
    next.picture = std::make_shared<std::vector<uint8_t>>(bmpSize(width, height));
    bmpHeader(next.picture->data(), width, height);
    drawTo = disp->driver->flush_cb;
    disp->driver->flush_cb = keepFrame;
    lv_obj_invalidate(lv_disp_get_scr_act(disp));
    lv_obj_invalidate(lv_disp_get_layer_top(disp));
    lv_obj_invalidate(lv_disp_get_layer_sys(disp));
    lv_refr_now(disp);
    disp->driver->flush_cb = drawTo;
    drawTo = nullptr;
    next.ui = describeScreen(id);
    if (!next.drawn) // a panel that is not drawn to: the texts are of the objects as they stand
        next.picture.reset();
    next.at = millis();
    {
        const std::lock_guard<std::mutex> hold(lock);
        latest = next;
    }
    next = Frame();
}

// The frame a request means: the one of its id, or the last one. 0: answered already (not there yet, or gone).
bool frameFor(AsyncWebServerRequest *request, Frame &frame) {
    const uint32_t id = request->hasArg("id") ? static_cast<uint32_t>(request->arg("id").toInt()) : 0;
    {
        const std::lock_guard<std::mutex> hold(lock);
        frame = latest;
    }
    if (id == 0 ? frame.id != 0 : id == frame.id)
        return true;
    if (id > frame.id && id <= asked.load())
        request->send(202, "text/plain", "not drawn yet\n");
    else
        request->send(404, "text/plain", id == 0 ? "POST /api/display/capture first\n" : "a newer capture took its place\n");
    return false;
}

String info() {
    String out = "{\"version\":\"";
    out += BUILD_GIT_VERSION;
    out += "\",\"built\":\"";
    out += BUILD_TIMESTAMP;
    out += "\"";
#ifndef GAGGIMATE_SIM
    // The image's own hash: two builds can carry one version text, and this tells them apart (gm.py display info --image).
    char sha[65] = "";
    esp_ota_get_app_elf_sha256(sha, sizeof(sha));
    out += ",\"elfSha256\":\"";
    out += sha;
    out += "\"";
    if (const esp_partition_t *slot = esp_ota_get_running_partition()) {
        out += ",\"slot\":\"";
        out += slot->label;
        out += "\"";
    }
#else
    out += ",\"elfSha256\":\"\",\"slot\":\"sim\"";
#endif
    out += ",\"width\":";
    out += lv_disp_get_hor_res(nullptr);
    out += ",\"height\":";
    out += lv_disp_get_ver_res(nullptr);
    out += ",\"uptimeMs\":";
    out += static_cast<unsigned long>(millis());
    out += ",\"touch\":";
#ifdef GM_REMOTE_TOUCH
    out += touchOf != nullptr ? "true" : "false";
#else
    out += "false";
#endif
    out += "}\n";
    return out;
}

} // namespace

void begin() {
    lv_timer_create(poll, POLL_MS, nullptr);
    if (lv_disp_t *disp = lv_disp_get_default()) {
        monitorOf = disp->driver->monitor_cb;
        disp->driver->monitor_cb = frameDrawn;
    }
}

void touchWith(Touch with) { touchOf = with; }

void touch(int x0, int y0, int x1, int y1, uint32_t ms) {
    if (touchOf != nullptr)
        touchOf(x0, y0, x1, y1, ms);
}

void routes(AsyncWebServer &server) {
    server.on("/api/display/capture", [](AsyncWebServerRequest *request) {
        if (request->method() != HTTP_POST) {
            request->send(405, "text/plain", "POST /api/display/capture\n");
            return;
        }
        request->send(200, "application/json", String("{\"id\":") + static_cast<unsigned long>(++asked) + "}\n");
    });
    server.on("/api/display/ui", [](AsyncWebServerRequest *request) {
        Frame frame;
        if (!frameFor(request, frame))
            return;
        const auto ui = frame.ui;
        AsyncWebServerResponse *response =
            request->beginResponse("application/json", ui->size(), [ui](uint8_t *buffer, size_t room, size_t index) {
                const size_t count = std::min(room, ui->size() - index);
                memcpy(buffer, ui->data() + index, count);
                return count;
            });
        response->addHeader("X-Frame-Drawn", frame.drawn ? "1" : "0");
        request->send(response);
    });
    server.on("/api/display/screenshot", [](AsyncWebServerRequest *request) {
        Frame frame;
        if (!frameFor(request, frame))
            return;
        const auto picture = frame.picture;
        if (!picture) {
            request->send(404, "text/plain",
                          frame.drawn ? "kept for a minute only: capture again\n" : "the panel drew no frame\n");
            return;
        }
        request->send(request->beginResponse("image/bmp", picture->size(), [picture](uint8_t *buffer, size_t room, size_t index) {
            const size_t count = std::min(room, picture->size() - index);
            memcpy(buffer, picture->data() + index, count);
            return count;
        }));
    });
    server.on("/api/display/record", [](AsyncWebServerRequest *request) {
        if (request->method() == HTTP_POST) {
            const long ms = request->hasArg("ms") ? request->arg("ms").toInt() : 3000;
            if (ms <= 0) {
                request->send(400, "text/plain", "POST /api/display/record?ms=N\n");
                return;
            }
            recordAsked = static_cast<uint32_t>(ms);
            request->send(200, "text/plain", "ok\n");
            return;
        }
        auto out = std::make_shared<std::string>();
        {
            const std::lock_guard<std::mutex> hold(lock);
            *out += "{\"recording\":";
            *out += recording || recordAsked != 0 ? "true" : "false";
            *out += ",\"frames\":[";
            for (const Recorded &frame : recorded) {
                *out += out->back() == '[' ? "\n{" : ",\n{";
                *out += frameHead(frame.ms);
                *out += frame.objects;
                *out += '}';
            }
            *out += "\n]}\n";
        }
        request->send(request->beginResponse("application/json", out->size(), [out](uint8_t *buffer, size_t room, size_t index) {
            const size_t count = std::min(room, out->size() - index);
            memcpy(buffer, out->data() + index, count);
            return count;
        }));
    });
    server.on("/api/display/info", [](AsyncWebServerRequest *request) { request->send(200, "application/json", info()); });
#ifdef GM_REMOTE_TOUCH
    server.on("/api/display/tap", [](AsyncWebServerRequest *request) {
        if (request->method() != HTTP_POST || !request->hasArg("x") || !request->hasArg("y")) {
            request->send(400, "text/plain", "POST /api/display/tap?x=N&y=N[&tox=N&toy=N][&ms=N]\n");
            return;
        }
        if (touchOf == nullptr) {
            request->send(503, "text/plain", "this display's driver takes no remote touch\n");
            return;
        }
        const int x = request->arg("x").toInt();
        const int y = request->arg("y").toInt();
        touch(x, y, request->hasArg("tox") ? request->arg("tox").toInt() : x,
              request->hasArg("toy") ? request->arg("toy").toInt() : y,
              request->hasArg("ms") ? static_cast<uint32_t>(std::max(0L, request->arg("ms").toInt())) : 0);
        request->send(200, "text/plain", "ok\n");
    });
#endif
}

} // namespace remote_screen

#endif // GM_REMOTE_SCREEN
