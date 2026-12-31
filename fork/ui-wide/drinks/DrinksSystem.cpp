// Built only with the drinks UI: the wide envs without it compile this folder too.
#if defined(GM_DRINKS)

#include "DrinksSystem.h"

#include "DrinksAssets.h"
#include "DrinksRest.h"
#ifdef GM_CONTROLLER_SLOTS
#include <ControllerSlots.h>
#endif
#include <GuardView.h>
#include <ToolRunCleanup.h>
#include <WiFi.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <display/core/Controller.h>
#include <display/core/constants.h>
#include <display/core/process/BrewProcess.h>
#include <display/ui/default/DefaultUI.h>
#include <display/util/ApSsid.h>
#include <eez/actions.h>
#include <string>
#include <version.h>

using namespace drinks_ui;

namespace {
constexpr uint32_t kUpdateMs = 250;
constexpr int kScreenH = 240; // standby, the welcome and Info cover the status bar too
// The code is as large as the display's height allows: 29 squares of 6 px, which hold the network's name and password,
// and the quiet zone of 4 squares on each side that scanners need.
constexpr int kQrSquare = 6;
constexpr int kQrSize = 29 * kQrSquare;
constexpr int kQrBox = kQrSize + 8 * kQrSquare;
constexpr int kQrEdge = (kScreenH - kQrBox) / 2;
constexpr int kTextX = kQrEdge + kQrBox + 20; // the text beside the code starts here
constexpr int kTextW = kWidth - kTextX - 16;
constexpr int kTextY = 42;
constexpr int kTextSpace = 4; // between two lines
constexpr int kContinueW = 150;
constexpr int kContinueH = 48;
constexpr int kNameY = 162 - kTop;
constexpr int kStepY = 92 - kTop;
constexpr int kTimeY = 138 - kTop;
constexpr int kTotalY = 174 - kTop; // the bar's middle; the total sits under its right end
constexpr int kBarX = 140;          // the time's bar, between the name's column and Stop's
constexpr int kBarW = 260;
constexpr int kStepW = 300; // "Calibration in progress" on one line
constexpr int kPillY = 174 - kTop;
constexpr int kHintY = 231;
// The start screen's cup: drinks_start_cup, drawn at 2.5 px a unit, and the room inside it, which the coffee fills. The
// picture stands a little left, so that the cup with its handle is in the middle.
constexpr int kCupX = (kWidth - 120) / 2 - 6, kCupY = 34;
constexpr int kCupInsideX = 30, kCupInsideTop = 38, kCupInsideW = 55, kCupInsideH = 57;
constexpr int kStartTextY = 190;
constexpr uint32_t kFillMs = 300;
const lv_color_t kStartCoffee = lv_color_hex(0x965C32);
const lv_color_t kCream = cream();
const lv_color_t kGrey = creamMuted();
const lv_color_t kAmber = lv_color_hex(0xFFB054);
const lv_color_t kFault = lv_color_hex(0xFF6A4D);
const lv_color_t kClockDim = lv_color_hex(0x5E5A52); // the idle clock: readable across the room, not glaring
const lv_color_t kHintDim = lv_color_hex(0x4A453D);  // no brighter than the clock
const lv_color_t kStopRed = lv_color_hex(0xC0392B);
const lv_color_t kCleaning = lv_color_hex(0x5A8C8C);
const lv_color_t kWaterPill = lv_color_hex(0x5E7FA6);
constexpr uint32_t kWaterTopRgb = 0x7898BE, kWaterBottomRgb = 0x22384F, kWaterSurfaceRgb = 0x8FB0D6;
constexpr int kStepsX = 150, kStepsY = 206 - kTop, kStepsW = 230; // a descale's steps, under its step's name
constexpr int kFlushX = 262;                                      // the middle, between the name's column and Stop's
const lv_color_t kCool = lv_color_hex(0x6E9BFF);                  // cooling the boiler

lv_obj_t *cover(int y, int h) {
    lv_obj_t *o = plain(lv_layer_top());
    lv_obj_set_size(o, kWidth, h);
    lv_obj_set_pos(o, 0, y);
    lv_obj_set_style_bg_color(o, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    return o;
}

// An EEZ label's text, or "" while its screen is not built.
const char *textOf(lv_obj_t *l) { return l != nullptr ? lv_label_get_text(l) : ""; }

// Against burn-in of the AMOLED: what stays on standby moves a few pixels each minute (Petr, 2026-12-24), on a path that
// keeps it on the screen.
const int8_t *burnInShift() {
    static constexpr int8_t kShift[][2] = {{0, 0}, {8, -4}, {-5, 3}, {10, 2}, {-9, -5}, {4, 4}, {-10, 0}, {6, -6}};
    return kShift[(lv_tick_get() / 60000u) % (sizeof(kShift) / sizeof(kShift[0]))];
}

struct Fault {
    const char *title, *step;
};

// What stops every shot, named with the one thing to do about it (Petr, 2026-12-24); title nullptr: nothing does. The
// steps follow how each one clears: the controller's own faults hold until it restarts, except the pressure sensor's,
// which clears after a second of readings (fork/docs/architecture/faults-and-watchdog.md).
Fault faultOf(const Controller *controller) {
    switch (controller->getSystemState()) {
    case SYSTEM_ERROR:
        switch (controller->getError()) {
        case ERROR_CODE_ZERO_CROSS:
            return {"Pump fault", "Switch the machine off and on."};
        case ERROR_CODE_HEATER_RISE:
            return {"Boiler not heating",
                    "Switch off and let it cool.\nIf it comes back, check the heater\nand the thermocouple."};
        case ERROR_CODE_RUNAWAY:
            return {"Temperature fault", "Switch off and let it cool,\nthen switch on."};
        case ERROR_CODE_PRESSURE_SENSOR:
            return {"Pressure sensor fault", "If it stays,\nswitch the machine off and on."};
        default:
            return {"Controller fault", "Switch the machine off and on."};
        }
    case SYSTEM_PROTOCOL_MISMATCH:
        // Upstream's line names the side that is behind.
        return {"Versions don't match",
                controller->getSystemStateMessage().endsWith("display") ? "Update the display." : "Update the controller."};
    case SYSTEM_WAITING_CONTROLLER:
        return {"No controller", "Waiting for it to answer."};
    default:
        return {nullptr, nullptr};
    }
}
} // namespace

void DrinksSystem::init() {
    build();
    show(View::Start); // from the first frame on
}

void DrinksSystem::build() {
    buildStart();
    buildStandby();
    buildAccess();
    buildProgram();
}

void DrinksSystem::buildStart() {
    _start = cover(0, kScreenH);
    lv_obj_add_event_cb(_start, onStartTap, LV_EVENT_CLICKED, this);
    // The coffee is a tall pill, cut off at its level: round at the bottom as the cup, flat on top.
    _startCoffee = plain(_start);
    lv_obj_set_pos(_startCoffee, kCupX + kCupInsideX, kCupY + kCupInsideTop + kCupInsideH);
    lv_obj_set_size(_startCoffee, kCupInsideW, 0);
    lv_obj_t *pill = plain(_startCoffee);
    lv_obj_set_size(pill, kCupInsideW, kCupInsideH + kCupInsideW);
    lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(pill, kStartCoffee, 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_align(pill, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_t *cup = lv_img_create(_start);
    lv_img_set_src(cup, &drinks_start_cup);
    lv_obj_set_style_img_recolor(cup, kCream, 0);
    lv_obj_set_style_img_recolor_opa(cup, LV_OPA_COVER, 0);
    lv_obj_set_pos(cup, kCupX, kCupY);
    _startText = label(_start, &drinks_font_title_34, kGrey);
    lv_obj_set_width(_startText, kWidth);
    lv_obj_set_style_text_align(_startText, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(_startText, "Starting");
    lv_obj_set_pos(_startText, 0, kStartTextY - lv_font_get_line_height(&drinks_font_title_34) / 2);
}

// The coffee rises to this many of its three parts.
void DrinksSystem::fillCup(int parts) {
    if (parts == _startParts)
        return;
    _startParts = parts;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, _startCoffee);
    lv_anim_set_values(&a, lv_obj_get_style_height(_startCoffee, LV_PART_MAIN), kCupInsideH * parts / 3);
    lv_anim_set_time(&a, kFillMs);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, [](void *var, int32_t h) {
        auto *coffee = static_cast<lv_obj_t *>(var);
        lv_obj_set_height(coffee, h);
        lv_obj_set_y(coffee, kCupY + kCupInsideTop + kCupInsideH - h);
    });
    lv_anim_start(&a);
}

// False once the start is over.
bool DrinksSystem::updateStart(uint32_t now) {
    if (_start == nullptr)
        return false;
    const SystemState state = _controller->getSystemState();
    start_screen::Input in;
    in.ready = state == SYSTEM_READY;
    in.noAnswer = state == SYSTEM_WAITING_CONTROLLER;
    in.updating = state == SYSTEM_UPDATING;
    in.fault = state == SYSTEM_ERROR;
#ifdef GM_CONTROLLER_SLOTS
    in.checking = ControllerSlots::instance().starting();
#endif
    // A controller of another version is brought up to date by that check; without one it is a fault.
    if (state == SYSTEM_PROTOCOL_MISMATCH)
        (in.checking ? in.ready : in.fault) = true;
    in.busy = _controller->isActive() || state == SYSTEM_AUTOTUNING;
    in.network = _ui->hasAccess();
    in.welcome = _ui->isWelcomeActive();
    // The display's own network has no internet to take the time from.
    in.noClock = _ui->getCurrentScreen() == SCREEN_ID_STANDBY_SCREEN && !_ui->isApActive() && textOf(objects.time)[0] == '\0';
    if (_startTracker.update(now, in)) {
        fillCup(_startTracker.parts());
        setText(_startText, _startTracker.updating() ? "Updating the controller" : "Starting");
        return true;
    }
    if (Driver *panel = _ui->getPanelDriver())
        panel->animateNextFrame(FrameAnimation{}); // fades into what follows
    return false;
}

void DrinksSystem::buildStandby() {
    _standby = cover(0, kScreenH);
    lv_obj_add_event_cb(_standby, onWake, LV_EVENT_CLICKED, this);
    // A screensaver: the clock large and dim (Petr, 2026-12-24); a fault or status line makes it smaller and leaves
    // the line bright.
    _clock = label(_standby, &drinks_font_clock_140, kClockDim);
    lv_obj_set_style_text_letter_space(_clock, -6, 0);
    // Upstream's status line, on one line: a longer one scrolls slowly, from its beginning (Petr, 2026-12-24).
    _status = label(_standby, &drinks_font_text_24, kAmber);
    lv_obj_set_width(_status, kWidth - 48);
    lv_obj_set_style_text_align(_status, LV_TEXT_ALIGN_CENTER, 0);
    rolling(_status);
    _wakeHint = label(_standby, &drinks_font_text_20, kHintDim);
    lv_label_set_text(_wakeHint, "Touch to wake");
    lv_obj_update_layout(_wakeHint);
    centreAt(_wakeHint, kWidth / 2, kHintY - 10);

    _fault = plain(_standby);
    lv_obj_set_size(_fault, kWidth, kScreenH);
    lv_obj_clear_flag(_fault, LV_OBJ_FLAG_CLICKABLE); // a tap still reaches the standby screen: refused, as upstream's
    _faultClock = label(_fault, &drinks_font_text_20, kGrey);
    _faultTitle = label(_fault, &drinks_font_title_34, kFault);
    _faultStep = label(_fault, &drinks_font_text_24, kCream);
    lv_obj_set_width(_faultStep, kWidth - 48);
    lv_label_set_long_mode(_faultStep, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(_faultStep, LV_TEXT_ALIGN_CENTER, 0);
    setHidden(_fault, true);
}

void DrinksSystem::buildAccess() {
    _access = cover(0, kScreenH);
    lv_obj_t *box = plain(_access);
    lv_obj_set_size(box, kQrBox, kQrBox);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_bg_color(box, kCream, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_pos(box, kQrEdge, kQrEdge);
    _qr = lv_qrcode_create(box, kQrSize, lv_color_black(), kCream);
    lv_obj_center(_qr);
    _accessTitle = label(_access, &drinks_font_text_24, kCream);
    lv_obj_set_pos(_accessTitle, kTextX, 12);
    _accessText = label(_access, &drinks_font_text_20, kGrey);
    lv_obj_set_width(_accessText, kTextW);
    lv_label_set_long_mode(_accessText, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_line_space(_accessText, kTextSpace, 0);
    lv_obj_set_pos(_accessText, kTextX, kTextY);

    _continue = plain(_access);
    lv_obj_set_size(_continue, kContinueW, kContinueH);
    lv_obj_set_style_radius(_continue, 24, 0);
    lv_obj_set_style_bg_color(_continue, kCream, 0);
    lv_obj_set_style_bg_opa(_continue, LV_OPA_COVER, 0);
    lv_obj_add_flag(_continue, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *l = label(_continue, &drinks_font_text_20, lv_color_black());
    lv_label_set_text(l, "Continue");
    lv_obj_center(l);
    lv_obj_add_event_cb(_continue, onContinue, LV_EVENT_CLICKED, this);

    // Info goes back on a swipe up, as the drinks' other screens, or on a tap.
    _backHint = label(_access, &lv_font_montserrat_14, creamHint());
    lv_label_set_text(_backHint, LV_SYMBOL_UP);
    lv_obj_update_layout(_backHint);
    centreAt(_backHint, kWidth / 2, kHintY);
    lv_obj_add_event_cb(_access, onInfoBack, LV_EVENT_GESTURE, this);
    lv_obj_add_event_cb(_access, onInfoBack, LV_EVENT_CLICKED, this);
}

void DrinksSystem::buildProgram() {
    _program = cover(kTop, kHeight);
    // As water's: a symbol, where the other screens have a picture.
    _programSymbol = label(_program, &lv_font_montserrat_34, kCream);
    lv_label_set_text(_programSymbol, LV_SYMBOL_REFRESH);
    lv_obj_update_layout(_programSymbol);
    centreAt(_programSymbol, kColumnX[0], kButtonY);
    // Cooling the boiler (#470) runs as a program of its own.
    _programSnow = lv_img_create(_program);
    lv_img_set_src(_programSnow, &drinks_icon_snow);
    lv_obj_set_style_img_recolor(_programSnow, kCool, 0);
    lv_obj_set_style_img_recolor_opa(_programSnow, LV_OPA_COVER, 0);
    lv_obj_update_layout(_programSnow);
    centreAt(_programSnow, kColumnX[0], kButtonY);
    lv_obj_add_flag(_programSnow, LV_OBJ_FLAG_HIDDEN);
    _programName = label(_program, &drinks_font_text_21, kCream);
    lv_obj_set_width(_programName, 132);
    lv_obj_set_style_text_align(_programName, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(_programName, LV_LABEL_LONG_WRAP);
    _programStep = label(_program, &drinks_font_text_24, kCream);
    lv_obj_set_width(_programStep, kStepW);
    lv_obj_set_style_text_align(_programStep, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(_programStep, LV_LABEL_LONG_WRAP);
    _programTime = label(_program, &drinks_font_value_34, kCream);
    // The program's time as a bar from left to right, its whole length at the right end (Petr, 2026-12-24).
    _programTrack = plain(_program);
    lv_obj_set_size(_programTrack, kBarW, 6);
    lv_obj_set_style_radius(_programTrack, 3, 0);
    lv_obj_set_style_bg_color(_programTrack, kCream, 0);
    lv_obj_set_style_bg_opa(_programTrack, 80, 0);
    lv_obj_set_pos(_programTrack, kBarX, kTotalY - 3);
    _programBar = plain(_programTrack);
    lv_obj_set_size(_programBar, 0, 6);
    lv_obj_set_style_radius(_programBar, 3, 0);
    lv_obj_set_style_bg_color(_programBar, kCream, 0);
    lv_obj_set_style_bg_opa(_programBar, LV_OPA_COVER, 0);
    _programTotal = label(_program, &drinks_font_text_20, kGrey);

    _stop = circle(_program, kButtonD, kColumnX[3], kButtonY);
    lv_obj_set_style_border_width(_stop, 2, 0);
    lv_obj_set_style_border_color(_stop, kCream, 0);
    lv_obj_set_style_bg_color(_stop, kCream, 0);
    lv_obj_set_style_bg_color(_stop, lv_color_hex(0xA89F94), LV_STATE_PRESSED);
    lv_obj_add_flag(_stop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(_stop, 16);
    lv_obj_t *square = plain(_stop);
    lv_obj_set_size(square, 26, 26);
    lv_obj_set_style_radius(square, 4, 0);
    lv_obj_set_style_bg_color(square, kStopRed, 0);
    lv_obj_set_style_bg_opa(square, LV_OPA_COVER, 0);
    lv_obj_center(square);
    lv_obj_add_event_cb(_stop, onStop, LV_EVENT_CLICKED, this);
    _badge.build(_program, kButtonD, kColumnX[3], kButtonY, kPillY, &drinks_font_text_16);

    _water.create(_program, kWaterTopRgb, kWaterBottomRgb, kWaterSurfaceRgb);
    _flushLeft = label(_program, &drinks_font_number_96, kCream);
    _flushUnit = label(_program, &drinks_font_text_24, kCream);
    lv_label_set_text(_flushUnit, "s");
    _flushOf = label(_program, &drinks_font_text_24, kCream);
    _steps.create(_program, kStepsX, kStepsY, kStepsW);
    _stepsTotal = label(_program, &drinks_font_text_20, kGrey);
    for (lv_obj_t *o : {_water.obj(), _flushLeft, _flushUnit, _flushOf, _steps.obj(), _stepsTotal})
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

void DrinksSystem::show(View view) {
    if (view == _view)
        return;
    _view = view;
    if (_start != nullptr) {
        setHidden(_start, view != View::Start);
        if (view != View::Start) {
            lv_anim_del(_startCoffee, nullptr);
            lv_obj_del(_start);
            _start = nullptr;
        }
    }
    setHidden(_standby, view != View::Standby);
    setHidden(_access, view != View::Welcome && view != View::Info);
    setHidden(_program, view != View::Program);
    _qrFilled = false;
    _lastUpdateMs = 0;
    for (lv_obj_t *o : {_start, _standby, _access, _program})
        if (o != nullptr && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN))
            lv_obj_move_foreground(o); // over the drinks screens built before it; the questions come later
}

// Whether the clock covers the screen the machine is on.
bool DrinksSystem::updateIdleClock(uint32_t now) {
    const bool question = _question && _question();
    if (question && !_questionShown)
        _questionAtMs = now;
    _questionShown = question;
    const lv_indev_t *touch = lv_indev_get_next(nullptr);
    const unsigned long lastAction = _controller->getLastActionAt(); // read before the time, so that the difference cannot wrap
    idle_clock::Input in;
    in.machineIdleMs = millis() - lastAction;
    in.touchIdleMs = std::min<uint32_t>(lv_disp_get_inactive_time(nullptr), now - _questionAtMs);
    in.touching = touch != nullptr && touch->proc.state == LV_INDEV_STATE_PRESSED;
    in.running = _controller->isActive();
    in.hasTime = _ui->clockText()[0] != '\0';
    return _idleClock.update(in);
}

void DrinksSystem::loop() {
    if (_standby == nullptr)
        return;
    View want = View::Hidden;
    switch (_ui->getCurrentScreen()) {
    case SCREEN_ID_STANDBY_SCREEN:
        want = View::Standby;
        break;
    case SCREEN_ID_WELCOME_SCREEN:
        want = View::Welcome;
        break;
    case SCREEN_ID_INFO_SCREEN:
        want = View::Info;
        break;
    case SCREEN_ID_STATUS_SCREEN:
        // Shots the drinks run show on their own screen; what is left there is a cleaning program, or a process on its
        // way out.
        want = _coveredBy && _coveredBy() ? View::Hidden : View::Program;
        break;
    default:
        break;
    }
    const uint32_t now = lv_tick_get();
    const bool idle = updateIdleClock(now) && want != View::Standby && want != View::Welcome;
    if (idle)
        want = View::Standby;
    if (updateStart(now))
        want = View::Start;
    if (idle != _idle && want != View::Start) {
        _idle = idle;
        _lastUpdateMs = 0;
        if (idle || want != View::Standby) { // from the clock to standby only the line under it changes
            const Settings &settings = _controller->getSettings();
            _ui->setBrightness(idle ? settings.getStandbyBrightness() : settings.getMainBrightness());
            if (Driver *panel = _ui->getPanelDriver())
                panel->animateNextFrame(FrameAnimation{});
        }
    }
    show(want);
    if (_view == View::Hidden || _view == View::Start ||
        (now - _lastUpdateMs < kUpdateMs && _lastUpdateMs != 0 && !_ui->barDegreesChanged()))
        return;
    _lastUpdateMs = now;
    if (_view == View::Standby)
        updateStandby();
    else if (_view == View::Program)
        updateProgram();
    else
        updateAccess();
}

bool DrinksSystem::updateFault() {
    const Fault fault = faultOf(_controller);
    setHidden(_fault, fault.title == nullptr);
    for (lv_obj_t *o : {_clock, _status, _wakeHint})
        if (fault.title != nullptr)
            setHidden(o, true);
    if (fault.title == nullptr)
        return false;
    const int8_t *shift = burnInShift();
    lv_obj_set_style_translate_x(_fault, shift[0], 0);
    lv_obj_set_style_translate_y(_fault, shift[1], 0);
    const bool moved =
        setText(_faultClock, textOf(objects.time)) | setText(_faultTitle, fault.title) | setText(_faultStep, fault.step);
    if (moved) {
        lv_obj_update_layout(_fault);
        centreAt(_faultClock, kWidth / 2, 30);
        centreAt(_faultTitle, kWidth / 2, 94);
        centreAt(_faultStep, kWidth / 2, 136 + lv_obj_get_height(_faultStep) / 2);
    }
    return true;
}

void DrinksSystem::updateStandby() {
    if (updateFault())
        return;
    const char *time = _idle ? _ui->clockText() : textOf(objects.time);
    const bool hasTime = time[0] != '\0';
    bool moved = setText(_clock, hasTime ? time : "");
    setHidden(_clock, !hasTime);
    // Upstream works its status line out for its own standby screen, which stays under this one.
    const char *status = _idle ? "" : textOf(objects.status);
    const bool fault = _controller->isErrorState();
    lv_obj_set_style_text_color(_status, fault ? kFault : kAmber, 0);
    if (setText(_status, status)) {
        rollFromStart(_status);
        moved = true;
    }
    setHidden(_status, status[0] == '\0');
    setHidden(_wakeHint, status[0] != '\0');
    // While the machine is on, its temperature in the hint's place tells it from standby.
    char hint[16] = "Touch to wake";
    if (_idle)
        std::snprintf(hint, sizeof(hint), "%d\xC2\xB0", _ui->barDegrees());
    if (setText(_wakeHint, hint)) {
        lv_obj_set_style_text_color(_wakeHint, _idle ? kClockDim : kHintDim, 0);
        lv_obj_update_layout(_wakeHint);
        centreAt(_wakeHint, kWidth / 2, kHintY - 10);
    }
    const bool idle = status[0] == '\0';
    // The large clock for a 24-hour time; a 12-hour one with its " PM" is too wide and takes the smaller font, still
    // dim. "00:00", the widest, measures about 390 px, well clear of the edges with the burn-in shifts below.
    const lv_font_t *clockFont = idle && std::strchr(time, ' ') == nullptr ? &drinks_font_clock_140 : &drinks_font_number_96;
    if (lv_obj_get_style_text_font(_clock, LV_PART_MAIN) != clockFont) {
        lv_obj_set_style_text_font(_clock, clockFont, 0);
        moved = true;
    }
    const lv_color_t clockColour = idle ? kClockDim : kCream;
    if (lv_obj_get_style_text_color(_clock, LV_PART_MAIN).full != clockColour.full)
        lv_obj_set_style_text_color(_clock, clockColour, 0);
    const int8_t *shift = burnInShift();
    if (lv_obj_get_style_translate_x(_clock, LV_PART_MAIN) != shift[0] ||
        lv_obj_get_style_translate_y(_clock, LV_PART_MAIN) != shift[1]) {
        for (lv_obj_t *o : {_clock, _status, _wakeHint}) {
            lv_obj_set_style_translate_x(o, shift[0], 0);
            lv_obj_set_style_translate_y(o, shift[1], 0);
        }
    }
    if (moved) {
        lv_obj_update_layout(_standby);
        const int statusH = status[0] != '\0' ? lv_obj_get_height(_status) + 16 : 0;
        const int clockH = hasTime ? lv_obj_get_height(_clock) : 0;
        const int top = (kScreenH - clockH - statusH) / 2;
        if (hasTime)
            centreAt(_clock, kWidth / 2, top + clockH / 2);
        if (statusH > 0)
            centreAt(_status, kWidth / 2, top + clockH + statusH / 2 + (hasTime ? 8 : 0));
    }
}

void DrinksSystem::updateAccess() {
    const bool welcome = _view == View::Welcome;
    const bool ap = _ui->isApActive();
    const bool online = !ap && _ui->hasAccess() && WiFi.status() == WL_CONNECTED;
    const Code code = ap ? Code::JoinWifi : online ? Code::WebUi : Code::None;
    if (code != _code) {
        _code = code;
        _qrFilled = false; // the network changed: the code changes with it
    }
    if (!_qrFilled)
        _qrFilled = _ui->fillAccessQrCode(_qr);
    setHidden(lv_obj_get_parent(_qr), !_qrFilled || code == Code::None);
    setHidden(_continue, !welcome);
    setHidden(_backHint, welcome);
    // Lines of 25 px, down to Continue or to the hint: a long password takes the place of what follows it.
    const int textH = (welcome ? 5 : 7) * 25;
    lv_obj_set_height(_accessText, textH);
    const char *title = "GaggiMate";
    if (welcome)
        title = "Welcome";
    else if (ap)
        title = "Scan to join its Wi-Fi";
    else if (online)
        title = "Scan for the web UI";
    setText(_accessTitle, title);
    std::string network; // the display's own, for a computer, which can't scan the code
    if (ap) {
        network = std::string("Wi-Fi: ") + apSsid().c_str();
        const String password = _controller->getSettings().getWifiApPassword();
        if (!password.isEmpty())
            network += std::string("\nPassword: ") + password.c_str();
        network += std::string("\nOpen ") + WIFI_AP_IP.toString().c_str();
    }
    std::string text;
    if (welcome) {
        text = ap ? "Scan the code, or join\n" + network : "Scan the code to set up your machine.";
        const char *status = textOf(objects.status_1);
        if (status[0] != '\0')
            text += std::string("\n") + status;
    } else {
        if (ap)
            text = network;
        else if (online)
            text = std::string("Wi-Fi: ") + _controller->getSettings().getWifiSsid().c_str() + "\n" +
                   WiFi.localIP().toString().c_str();
        else
            text = "Wi-Fi: not connected\nIts own opens within about a minute";
        text += std::string("\nDisplay ") + BUILD_GIT_VERSION + "\nController " + _controller->getSystemInfo().version.c_str();
    }
    setText(_accessText, text.c_str());
    if (welcome) { // Continue stands in the middle of what the code and the text leave free
        lv_point_t size;
        lv_txt_get_size(&size, text.c_str(), &drinks_font_text_20, 0, kTextSpace, kTextW, LV_TEXT_FLAG_NONE);
        const int textEnd = kTextY + std::min<int>(size.y, textH);
        const int codeEnd = kQrEdge + kQrBox;
        lv_obj_set_pos(_continue, (codeEnd + kWidth - kContinueW) / 2, (textEnd + kScreenH - kContinueH) / 2);
    }
}

void DrinksSystem::updateProgram() {
    std::string name, step;
    float elapsed = 0.0f, total = 0.0f;
    bool running = false;
    size_t phaseIndex = 0;
    bool held = false; // a hold-to-flush: no end of its own
    tool_run::Tool tool = tool_run::Tool::None;
    float phaseElapsed = 0.0f, phaseLength = 0.0f, phaseMl = 0.0f, phasePumped = 0.0f;
    std::vector<float> lengths;
    {
        std::lock_guard<std::recursive_mutex> guard(_controller->getProcessLock());
        Process *p = _controller->getProcess();
        if (p == nullptr)
            p = _controller->getLastProcess();
        if (p != nullptr && p->getType() == MODE_BREW) {
            auto *bp = static_cast<BrewProcess *>(p);
            name = bp->profile.label.c_str();
            // Upstream marks its cleaning programs so in the profile list; here the screen says it.
            static const std::string kUtility = "[Utility] ";
            if (name.rfind(kUtility, 0) == 0)
                name.erase(0, kUtility.size());
            step = bp->currentPhase.name.c_str();
            tool = tool_run::toolOf(bp->profile.id.c_str());
            const unsigned long end = bp->finished != 0 ? bp->finished : ::millis();
            elapsed = (end - bp->processStarted) / 1000.0f;
            total = bp->getTotalDuration() / 1000.0f;
            running = bp->isActive();
            held = bp->holdPhase; // a hold-to-flush, its drain and its end included
            const unsigned long now = bp->finished != 0 ? bp->finished : ::millis();
            phaseIndex = bp->phaseIndex;
            phaseElapsed = (now - bp->currentPhaseStarted) / 1000.0f;
            phaseLength = bp->currentPhase.duration;
            for (const Phase &ph : bp->profile.phases)
                lengths.push_back(ph.duration);
            for (const Target &t : bp->currentPhase.targets) {
                if (t.type == TargetType::TARGET_TYPE_PUMPED)
                    phaseMl = t.value;
            }
            phasePumped = bp->waterPumped - bp->phaseStartedPumped;
        }
    }
    const guard_view::GuardView boiler = guard_view::guardView(_controller);
    const bool cooling = boiler.cooling == guard_view::GuardView::Cooling::Running;
    if (cooling != _cooling) {
        _cooling = cooling;
        _coolFrom = _controller->getCurrentTemp();
    }
    const bool snow = cooling || tool == tool_run::Tool::Cooling;
    if (snow != _snowShown) {
        _snowShown = snow;
        setHidden(_programSymbol, snow);
        setHidden(_programSnow, !snow);
    }
    const auto mmss = [](char *out, size_t n, const char *before, float s) {
        const unsigned t = static_cast<unsigned>(s + 0.5f);
        std::snprintf(out, n, "%s%u:%02u", before, t / 60, t % 60);
    };
    char a[16], b[24];
    float progress = total > 0.0f ? std::min(elapsed / total, 1.0f) : -1.0f;
    if (cooling) {
        // The boiler's temperature falling to the shot's, the bar as far as it has come, and the time left under it.
        const float now = _controller->getCurrentTemp();
        const float target = _controller->getProfileManager()->getSelectedProfile().temperature;
        char buf[24];
        std::snprintf(buf, sizeof(buf), "Target %d\xC2\xB0", wholeDegrees(target));
        name = buf;
        step = "Cooling in progress";
        std::snprintf(a, sizeof(a), "%d\xC2\xB0", _ui->barDegrees());
        if (boiler.coolingSecondsLeft >= 0)
            mmss(b, sizeof(b), "", static_cast<float>(boiler.coolingSecondsLeft));
        else
            b[0] = '\0';
        progress = _coolFrom > target ? std::max(0.0f, std::min((_coolFrom - now) / (_coolFrom - target), 1.0f)) : -1.0f;
    } else {
        mmss(a, sizeof(a), "", elapsed);
        mmss(b, sizeof(b), "", total);
        if (total <= 0.0f)
            b[0] = '\0';
    }
    // A pump tool of the web UI (#645). A calibration and a cooling end on a pressure, a temperature or by hand, so their
    // longest time says nothing.
    if (tool != tool_run::Tool::None) {
        const char *what = tool == tool_run::Tool::Cooling    ? "Cooling"
                           : tool == tool_run::Tool::TubeFill ? "Tube fill"
                                                              : "Calibration";
        name.clear();
        step = std::string(what) + (running ? " in progress" : " run ended"); // ended: until the web page goes on
        if (tool == tool_run::Tool::Cooling)
            std::snprintf(a, sizeof(a), "%d\xC2\xB0", _ui->barDegrees());
        if (tool != tool_run::Tool::TubeFill) {
            b[0] = '\0';
            progress = -1.0f;
        }
    }
    // A flush: the seconds left big, the water as far as it has come. A held flush has no end: its water rises over
    // ten seconds and the count goes up.
    const bool flush = !cooling && name == "Flush";
    // A descale: the step's time left, as a flush's. Water rises while a step pumps, as far as its amount, else its time.
    const bool descale = !cooling && name == "Descale" && !lengths.empty();
    if (flush != _flush || descale != _descale) {
        _flush = flush;
        _descale = descale;
        for (lv_obj_t *o : {_programStep, _programTime, _programTotal})
            setHidden(o, flush || descale);
        for (lv_obj_t *o : {_water.obj(), _flushLeft, _flushOf})
            setHidden(o, !flush && !descale);
        setHidden(_flushUnit, !flush);
        setHidden(_steps.obj(), !descale);
        setHidden(_stepsTotal, !descale);
        lv_label_set_text(_flushLeft, "");
        lv_label_set_text(_flushOf, "");
    }
    if (descale) {
        char left[12], sum[12];
        mmss(left, sizeof(left), "", std::max(phaseLength - phaseElapsed, 0.0f));
        mmss(sum, sizeof(sum), "", total);
        bool m = setText(_flushLeft, left);
        m = setText(_flushOf, step.c_str()) || m;
        m = setText(_stepsTotal, sum) || m;
        if (m) {
            lv_obj_update_layout(_program);
            centreAt(_flushLeft, kFlushX, kTimeY - 46);
            centreAt(_flushOf, kFlushX, kPillY - 6);
            lv_obj_set_pos(_stepsTotal, kStepsX + kStepsW + 10, kStepsY - lv_obj_get_height(_stepsTotal) / 2);
        }
        const float part = phaseLength > 0.0f ? phaseElapsed / phaseLength : 0.0f;
        // A portion ends on its amount or its time, whichever comes first.
        const bool pumping = phaseMl > 0.0f;
        const float done = pumping ? std::max(part, phasePumped / phaseMl) : part;
        _steps.set(lengths, phaseIndex, done);
        _water.set(running && pumping ? std::min(done, 1.0f) : 0.0f);
    }
    if (flush) {
        char left[8], of[16];
        // Its first phase carries the hold's safety cap, so the total says nothing while it is held.
        const bool timed = total > 0.0f && !held;
        const float remaining = timed ? std::max(total - elapsed, 0.0f) : elapsed;
        std::snprintf(left, sizeof(left), "%d", static_cast<int>(timed ? std::ceil(remaining) : remaining));
        if (timed)
            std::snprintf(of, sizeof(of), "of %d s", static_cast<int>(std::lround(total)));
        else
            of[0] = '\0';
        bool m = setText(_flushLeft, left);
        m = setText(_flushOf, of) || m;
        if (m) {
            lv_obj_update_layout(_program);
            const int w = lv_obj_get_width(_flushLeft), uw = lv_obj_get_width(_flushUnit);
            const int x = kFlushX - (w + 6 + uw) / 2;
            lv_obj_set_pos(_flushLeft, x, kTimeY - 46 - lv_obj_get_height(_flushLeft) / 2);
            lv_obj_set_pos(_flushUnit, x + w + 6,
                           kTimeY - 46 + lv_obj_get_height(_flushLeft) / 2 - lv_obj_get_height(_flushUnit) - 14);
            centreAt(_flushOf, kFlushX, kPillY);
        }
        _water.set(timed ? elapsed / total : std::min(elapsed / 10.0f, 1.0f));
    }
    bool moved = setText(_programName, name.c_str());
    moved = setText(_programStep, step.c_str()) || moved;
    moved = setText(_programTime, a) || moved;
    moved = setText(_programTotal, b) || moved;
    if (moved) {
        lv_obj_update_layout(_program);
        lv_obj_set_pos(_programName, kColumnX[0] - lv_obj_get_width(_programName) / 2,
                       kNameY - lv_font_get_line_height(&drinks_font_text_21) / 2);
        const int middle = progress < 0.0f ? kFlushX : kBarX + kBarW / 2; // over the bar, if there is one
        centreAt(_programStep, middle, kStepY);
        centreAt(_programTime, middle, kTimeY);
        lv_obj_set_pos(_programTotal, kBarX + kBarW - lv_obj_get_width(_programTotal), kTotalY + 8);
    }
    const lv_coord_t barW = progress > 0.0f ? static_cast<lv_coord_t>(kBarW * progress) : 0;
    if (lv_obj_get_width(_programBar) != barW)
        lv_obj_set_width(_programBar, barW);
    const lv_color_t barColour = snow ? kCool : kCream;
    if (lv_obj_get_style_bg_color(_programBar, LV_PART_MAIN).full != barColour.full)
        lv_obj_set_style_bg_color(_programBar, barColour, 0);
    setHidden(_programTrack, progress < 0.0f || flush || descale);
    setHidden(_stop, !running);
    if (cooling || (running && tool == tool_run::Tool::Cooling))
        _badge.show("Cooling", kCool, progress);
    else if (running && tool == tool_run::Tool::Calibration)
        _badge.show("Calibrating", kCleaning, progress);
    else if (running && tool == tool_run::Tool::TubeFill)
        _badge.show("Filling", kWaterPill, progress);
    else if (running && flush)
        _badge.show("Flushing", kWaterPill, progress);
    else if (running && descale)
        _badge.show(step.rfind("Rinse", 0) == 0 || step.rfind("Pause", 0) == 0 ? "Rinsing" : "Descaling", kWaterPill, progress);
    else if (running)
        _badge.show("Cleaning", kCleaning, progress);
    else
        _badge.hide();
}

// The full cup waiting for the time stands in for standby: a tap wakes the machine.
void DrinksSystem::onStartTap(lv_event_t *e) {
    if (static_cast<DrinksSystem *>(lv_event_get_user_data(e))->_startTracker.waitsForClock() && !restedTouch())
        action_on_wakeup(e);
}

void DrinksSystem::onWake(lv_event_t *e) {
    if (static_cast<DrinksSystem *>(lv_event_get_user_data(e))->_idle)
        return; // the machine is awake: the touch only ends the clock
    if (!restedTouch())
        action_on_wakeup(e); // as upstream's standby: refused while not ready
}

// Remembered, so that the next starts go on without the welcome. The web's setup still offers itself until it is done.
void DrinksSystem::onContinue(lv_event_t *e) {
    static_cast<DrinksSystem *>(lv_event_get_user_data(e))->_controller->getSettings().setWelcomeSeen(true);
    action_on_welcome_continue(e);
}

void DrinksSystem::onInfoBack(lv_event_t *e) {
    auto *self = static_cast<DrinksSystem *>(lv_event_get_user_data(e));
    if (self->_view != View::Info)
        return;
    if (lv_event_get_code(e) == LV_EVENT_GESTURE) {
        // Any swipe ends the touch here, so a sideways one isn't taken for a tap on release.
        lv_indev_wait_release(lv_indev_get_act());
        if (lv_indev_get_gesture_dir(lv_indev_get_act()) != LV_DIR_TOP)
            return;
    }
    self->_ui->changeScreen(SCREEN_ID_BREW_SCREEN);
}

void DrinksSystem::onStop(lv_event_t *e) { action_on_brew_cancel(e); } // as upstream's status screen stops it

#endif // GM_DRINKS
