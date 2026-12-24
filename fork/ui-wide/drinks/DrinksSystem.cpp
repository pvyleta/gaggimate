// Built only with the drinks UI: the wide envs without it compile this folder too.
#if defined(GM_DRINKS)

#include "DrinksSystem.h"

#include "DrinksAssets.h"
#include <WiFi.h>
#include <cstdio>
#include <display/core/Controller.h>
#include <display/core/constants.h>
#include <display/core/process/BrewProcess.h>
#include <display/ui/default/DefaultUI.h>
#include <eez/actions.h>
#include <string>
#include <version.h>

using namespace drinks_ui;

namespace {
constexpr uint32_t kUpdateMs = 250;
constexpr int kScreenH = 240; // standby, the welcome and Info cover the status bar too
constexpr int kQrBox = 152;   // the code on cream, with the quiet zone scanners need
constexpr int kQrSize = 132;
constexpr int kQrX = 40 + kQrBox / 2;
constexpr int kQrY = 104;
constexpr int kTextX = 220; // the text beside the code starts here
constexpr int kTextW = kWidth - kTextX - 24;
constexpr int kNameY = 162 - kTop;
constexpr int kStepY = 92 - kTop;
constexpr int kTimeY = 138 - kTop;
constexpr int kTotalY = 176 - kTop;
constexpr int kPillY = 174 - kTop;
constexpr int kHintY = 231;
const lv_color_t kCream = cream();
const lv_color_t kGrey = lv_color_hex(0xB8BCC4);
const lv_color_t kAmber = lv_color_hex(0xFFB054);
const lv_color_t kFault = lv_color_hex(0xFF6A4D);
const lv_color_t kStopRed = lv_color_hex(0xC0392B);
const lv_color_t kCleaning = lv_color_hex(0x5A8C8C);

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
} // namespace

void DrinksSystem::init() { build(); }

void DrinksSystem::build() {
    buildStandby();
    buildAccess();
    buildProgram();
}

void DrinksSystem::buildStandby() {
    _standby = cover(0, kScreenH);
    lv_obj_add_event_cb(_standby, onWake, LV_EVENT_CLICKED, this);
    _clock = label(_standby, &drinks_font_number_96, kCream);
    lv_obj_set_style_text_letter_space(_clock, -2, 0);
    // Upstream's status line: the fault, the wait for the controller, an update's progress. Wrapped, never cut.
    _status = label(_standby, &drinks_font_text_20, kAmber);
    lv_obj_set_width(_status, kWidth - 48);
    lv_obj_set_style_text_align(_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(_status, LV_LABEL_LONG_WRAP);
    _wakeHint = label(_standby, &drinks_font_text_14, lv_color_hex(0x8A8F99));
    lv_label_set_text(_wakeHint, "Touch to wake");
    lv_obj_update_layout(_wakeHint);
    centreAt(_wakeHint, kWidth / 2, kHintY - 4);
}

void DrinksSystem::buildAccess() {
    _access = cover(0, kScreenH);
    lv_obj_t *box = plain(_access);
    lv_obj_set_size(box, kQrBox, kQrBox);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_bg_color(box, kCream, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_pos(box, kQrX - kQrBox / 2, kQrY - kQrBox / 2);
    _qr = lv_qrcode_create(box, kQrSize, lv_color_black(), kCream);
    lv_obj_center(_qr);
    _qrCaption = label(_access, &drinks_font_text_14, kGrey);
    _accessTitle = label(_access, &drinks_font_text_24, kCream);
    lv_obj_set_pos(_accessTitle, kTextX, 34);
    _accessText = label(_access, &drinks_font_text_16, kGrey);
    lv_obj_set_width(_accessText, kTextW);
    lv_label_set_long_mode(_accessText, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(_accessText, 4, 0);
    lv_obj_set_pos(_accessText, kTextX, 74);

    _continue = plain(_access);
    lv_obj_set_size(_continue, 150, 48);
    lv_obj_set_pos(_continue, kTextX, 170);
    lv_obj_set_style_radius(_continue, 24, 0);
    lv_obj_set_style_bg_color(_continue, kCream, 0);
    lv_obj_set_style_bg_opa(_continue, LV_OPA_COVER, 0);
    lv_obj_add_flag(_continue, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *l = label(_continue, &drinks_font_text_20, lv_color_black());
    lv_label_set_text(l, "Continue");
    lv_obj_center(l);
    lv_obj_add_event_cb(_continue, onContinue, LV_EVENT_CLICKED, this);

    // Info goes back on a swipe up, as the drinks' other screens, or on a tap.
    _backHint = label(_access, &lv_font_montserrat_14, lv_color_hex(0x8A8F99));
    lv_label_set_text(_backHint, LV_SYMBOL_UP);
    lv_obj_update_layout(_backHint);
    centreAt(_backHint, kWidth / 2, kHintY);
    lv_obj_add_event_cb(_access, onInfoBack, LV_EVENT_GESTURE, this);
    lv_obj_add_event_cb(_access, onInfoBack, LV_EVENT_CLICKED, this);
}

void DrinksSystem::buildProgram() {
    _program = cover(kTop, kHeight);
    _programName = label(_program, &drinks_font_text_21, kCream);
    lv_obj_set_width(_programName, 132);
    lv_obj_set_style_text_align(_programName, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(_programName, LV_LABEL_LONG_WRAP);
    _programStep = label(_program, &drinks_font_text_24, kCream);
    lv_obj_set_width(_programStep, 250);
    lv_obj_set_style_text_align(_programStep, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(_programStep, LV_LABEL_LONG_WRAP);
    _programTime = label(_program, &drinks_font_value_34, kCream);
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
}

void DrinksSystem::show(View view) {
    if (view == _view)
        return;
    _view = view;
    setHidden(_standby, view != View::Standby);
    setHidden(_access, view != View::Welcome && view != View::Info);
    setHidden(_program, view != View::Program);
    _qrFilled = false;
    _lastUpdateMs = 0;
    for (lv_obj_t *o : {_standby, _access, _program})
        if (!lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN))
            lv_obj_move_foreground(o); // over the drinks screens built before it; the questions come later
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
    show(want);
    const uint32_t now = lv_tick_get();
    if (_view == View::Hidden || (now - _lastUpdateMs < kUpdateMs && _lastUpdateMs != 0))
        return;
    _lastUpdateMs = now;
    if (_view == View::Standby)
        updateStandby();
    else if (_view == View::Program)
        updateProgram();
    else
        updateAccess();
}

void DrinksSystem::updateStandby() {
    const char *time = textOf(objects.time);
    const bool hasTime = time[0] != '\0';
    bool moved = setText(_clock, hasTime ? time : "");
    setHidden(_clock, !hasTime);
    // Upstream works its status line out for its own standby screen, which stays under this one.
    const char *status = textOf(objects.status);
    const bool fault = _controller->isErrorState();
    lv_obj_set_style_text_color(_status, fault ? kFault : kAmber, 0);
    moved = setText(_status, status) || moved;
    setHidden(_status, status[0] == '\0');
    setHidden(_wakeHint, status[0] != '\0');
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
    const bool online = !ap && WiFi.status() == WL_CONNECTED;
    if (!_qrFilled) {
        _ui->fillAccessQrCode(_qr);
        _qrFilled = true;
    }
    setHidden(lv_obj_get_parent(_qr), !ap && !online);
    setHidden(_continue, !welcome);
    setHidden(_backHint, welcome);
    setText(_accessTitle, welcome ? "Welcome" : "GaggiMate");
    std::string text;
    if (welcome) {
        text = "Scan the code to set up your machine.";
        const char *status = textOf(objects.status_1);
        if (status[0] != '\0')
            text += std::string("\n") + status;
    } else {
        text = std::string("Display ") + BUILD_GIT_VERSION + "\nController " + _controller->getSystemInfo().version.c_str();
        if (ap)
            text += "\nWi-Fi: GaggiMate (its own network)";
        else if (online)
            text += std::string("\nWi-Fi: ") + _controller->getSettings().getWifiSsid().c_str() + " \xC2\xB7 " +
                    WiFi.localIP().toString().c_str();
        else
            text += "\nWi-Fi: not connected";
    }
    setText(_accessText, text.c_str());
    if (setText(_qrCaption, ap ? "Join its Wi-Fi" : online ? "Open the web UI" : "")) {
        lv_obj_update_layout(_qrCaption);
        centreAt(_qrCaption, kQrX, kQrY + kQrBox / 2 + 16);
        _qrFilled = false; // the network changed: the code changes with it
    }
}

void DrinksSystem::updateProgram() {
    std::string name, step;
    float elapsed = 0.0f, total = 0.0f;
    bool running = false;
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
            const unsigned long end = bp->finished != 0 ? bp->finished : ::millis();
            elapsed = (end - bp->processStarted) / 1000.0f;
            total = bp->getTotalDuration() / 1000.0f;
            running = bp->isActive();
        }
    }
    bool moved = setText(_programName, name.c_str());
    moved = setText(_programStep, step.c_str()) || moved;
    const auto mmss = [](char *out, size_t n, const char *before, float s) {
        const unsigned t = static_cast<unsigned>(s + 0.5f);
        std::snprintf(out, n, "%s%u:%02u", before, t / 60, t % 60);
    };
    char a[16], b[24];
    mmss(a, sizeof(a), "", elapsed);
    mmss(b, sizeof(b), "of ", total);
    moved = setText(_programTime, a) || moved;
    moved = setText(_programTotal, total > 0.0f ? b : "") || moved;
    if (moved) {
        lv_obj_update_layout(_program);
        centreAt(_programName, kColumnX[0], kNameY);
        centreAt(_programStep, kWidth / 2, kStepY);
        centreAt(_programTime, kWidth / 2, kTimeY);
        centreAt(_programTotal, kWidth / 2, kTotalY);
    }
    setHidden(_stop, !running);
    if (running)
        _badge.show("Cleaning", kCleaning, total > 0.0f ? elapsed / total : -1.0f);
    else
        _badge.hide();
}

void DrinksSystem::onWake(lv_event_t *e) { action_on_wakeup(e); } // as upstream's standby: refused while not ready

void DrinksSystem::onContinue(lv_event_t *e) { action_on_welcome_continue(e); }

void DrinksSystem::onInfoBack(lv_event_t *e) {
    auto *self = static_cast<DrinksSystem *>(lv_event_get_user_data(e));
    if (self->_view != View::Info)
        return;
    if (lv_event_get_code(e) == LV_EVENT_GESTURE) {
        if (lv_indev_get_gesture_dir(lv_indev_get_act()) != LV_DIR_TOP)
            return;
        lv_indev_wait_release(lv_indev_get_act());
    }
    self->_ui->changeScreen(SCREEN_ID_BREW_SCREEN);
}

void DrinksSystem::onStop(lv_event_t *e) { action_on_brew_cancel(e); } // as upstream's status screen stops it

#endif // GM_DRINKS
