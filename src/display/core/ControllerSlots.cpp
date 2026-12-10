#include "ControllerSlots.h"
#include "UpdateClaim.h"

#ifdef GM_CONTROLLER_SLOTS

#include <Preferences.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <display/controllerimages/controller_images.h>
#include <display/core/Controller.h>
#include <display/core/Event.h>
#include <display/core/PluginManager.h>
#include <display/core/constants.h>
#ifdef GM_REMOTE_LOG
#include <display/core/ControllerLog.h>
#endif

using namespace gm_uart_ota;

namespace {

constexpr const char *LOG_TAG = "ControllerSlots";
// Where the module keeps, across its restarts, a slot whose activations are used up (SpentSlot).
constexpr const char *PREFS_NAMESPACE = "ctrlslots";

char slotName(uint8_t slot) { return slot < SLOT_COUNT ? static_cast<char>('A' + slot) : '-'; }

const char *statusName(uint8_t status) {
    switch (status) {
    case STATUS_OK:
        return "ok";
    case STATUS_BAD_STATE:
        return "bad state";
    case STATUS_BEGIN_FAILED:
        return "begin failed";
    case STATUS_WRITE_FAILED:
        return "write failed";
    case STATUS_BAD_OFFSET:
        return "bad offset";
    case STATUS_VERIFY_FAILED:
        return "verify failed";
    case STATUS_MALFORMED:
        return "malformed";
    default:
        return "?";
    }
}

const char *modeName(int mode) {
    switch (mode) {
    case MODE_STANDBY:
        return "Standby";
    case MODE_BREW:
        return "Brew";
    case MODE_STEAM:
        return "Steam";
    case MODE_WATER:
        return "Water";
    case MODE_GRIND:
        return "Grind";
    default:
        return "?";
    }
}

// The first 4 bytes of an MD5, enough to tell builds apart in a log line.
void shortMd5(const uint8_t md5[MD5_LEN], char out[9]) { snprintf(out, 9, "%02x%02x%02x%02x", md5[0], md5[1], md5[2], md5[3]); }

uint8_t status(const uint8_t *answer) { return answer[1]; }
uint32_t value(const uint8_t *answer) { return getU32(answer + 2); }

} // namespace

ControllerSlots &ControllerSlots::instance() {
    static ControllerSlots slots;
    return slots;
}

void ControllerSlots::start(Controller &controller) {
    if (GM_CONTROLLER_IMAGE_COUNT < SLOT_COUNT) {
        ESP_LOGW(LOG_TAG, "Built without the controller images (fork/scripts/build/build_controller_images.sh): the controller "
                          "is not updated from this module");
        return;
    }
    _controller = &controller;
    _answers = xQueueCreate(2, sizeof(Answer));
    if (_answers == nullptr) {
        ESP_LOGE(LOG_TAG, "Could not start the controller update task");
        return;
    }
    // What ends a held mode besides the check (StartupModeHold.h). Registered before the task starts, so that nothing is held
    // without them.
    PluginManager *plugins = controller.getPluginManager();
    plugins->on("controller:mode:change", [this](Event const &event) {
        const int mode = event.getInt("value");
        bool dropped;
        {
            std::lock_guard<std::mutex> lock(_holdLock);
            const bool held = _hold.holding();
            _hold.onModeChange(mode);
            dropped = held && !_hold.holding() && mode == MODE_STANDBY;
        }
        if (dropped)
            note("Standby selected: the held mode is dropped");
    });
    plugins->on("controller:bluetooth:disconnect", [this](Event const &) {
        if (_phase.load() != Phase::Installing) {
            dropHeld("the controller link dropped");
            return;
        }
        // The install's own reset. Controller's disconnect path sets Standby right after this event; that Standby is not the
        // owner's, so the held mode stays.
        std::lock_guard<std::mutex> lock(_holdLock);
        _hold.linkLost();
    });
    plugins->on("controller:error", [this](Event const &) { dropHeld("the controller reported an error"); });
    plugins->on("controller:autotune:start", [this](Event const &) { dropHeld("autotune started"); });
    _phase = Phase::Checking;
    if (xTaskCreatePinnedToCore(taskFn, "CtrlSlots", 6144, this, 1, nullptr, 1) != pdPASS) {
        _phase = Phase::Off;
        ESP_LOGE(LOG_TAG, "Could not start the controller update task");
        return;
    }
}

void ControllerSlots::taskFn(void *arg) {
    auto *self = static_cast<ControllerSlots *>(arg);
    self->run();
    self->decided(); // every way out of the check ends it, also one that did not reach followUp()
    vTaskDelete(nullptr);
}

bool ControllerSlots::checking() const {
    const Phase phase = _phase.load();
    return phase == Phase::Checking || phase == Phase::Installing;
}

void ControllerSlots::decided() {
    if (checking())
        _phase = Phase::Done;
}

bool ControllerSlots::holdMode(int mode) {
    bool held;
    {
        std::lock_guard<std::mutex> lock(_holdLock);
        held = _hold.request(mode, checking(), millis());
    }
    if (held)
        note("%s waits until the controller check has decided (at most %lu s)", modeName(mode),
             static_cast<unsigned long>(StartupModeHold::LIMIT_MS / 1000));
    return held;
}

void ControllerSlots::dropHeld(const char *why) {
    bool held;
    {
        std::lock_guard<std::mutex> lock(_holdLock);
        held = _hold.drop();
    }
    if (held)
        note("%s: the held mode is dropped, the machine stays in Standby", why);
}

void ControllerSlots::loop() {
    using Stage = StartupModeHold::Stage;
    const Phase phase = _phase.load();
    const Stage stage = phase == Phase::Installing ? Stage::Installing
                        : phase == Phase::Checking ? Stage::Checking
                                                   : Stage::Decided;
    int mode;
    uint32_t cancels;
    {
        std::lock_guard<std::mutex> lock(_holdLock);
        mode = _hold.poll(stage, millis());
        cancels = _hold.cancels();
    }
    if (mode == StartupModeHold::NONE)
        return;
    if (stage == Stage::Checking)
        note("the check takes over %lu s: switching to %s now; an update waits for Standby",
             static_cast<unsigned long>(StartupModeHold::LIMIT_MS / 1000), modeName(mode));
    else
        note("switching to %s", modeName(mode));
    // Not under _holdLock: setMode() announces the change, and that handler takes the lock.
    _controller->setMode(mode);
    bool cancelled;
    {
        std::lock_guard<std::mutex> lock(_holdLock);
        cancelled = _hold.cancels() != cancels;
    }
    if (cancelled) {
        // A link loss, a controller error, an autotune start or the owner's Standby came between poll() and the switch. Each
        // of them would have dropped the held mode a moment earlier, so it wins over the switch.
        note("%s was cancelled while it was applied: back to Standby", modeName(mode));
        _controller->activateStandby();
    }
}

void ControllerSlots::note(const char *fmt, ...) {
    char line[160];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    ESP_LOGI(LOG_TAG, "%s", line);
#ifdef GM_REMOTE_LOG
    ControllerLog::instance().note("controller update: %s", line);
#endif
}

void ControllerSlots::onData(const uint8_t *data, size_t length) {
    if (length < RESPONSE_LEN || (data[0] & RESPONSE_FLAG) == 0)
        return;
    static Answer answer; // the transport's pump task is the only caller
    answer.length = static_cast<uint16_t>(std::min(length, sizeof(answer.data)));
    memcpy(answer.data, data, answer.length);
    xQueueSend(_answers, &answer, 0); // transact() drops stale answers, so a full queue may drop one
}

// Stop-and-wait as UartOtaSender::transact(): send, wait for the answer to this command, send again on a timeout.
bool ControllerSlots::transact(const uint8_t *request, size_t length, unsigned long timeoutMs, uint8_t attempts, Answer &out) {
    const uint8_t cmd = request[0];
    for (uint8_t attempt = 0; attempt < attempts; attempt++) {
        if (attempt > 0)
            ESP_LOGW(LOG_TAG, "No answer to 0x%02x, retry %u/%u", cmd, attempt, attempts - 1);
        xQueueReset(_answers); // anything queued belongs to an earlier, settled request
        if (!_uart->sendOn(UartTransport::CHANNEL_OTA, request, length)) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeoutMs);
        for (;;) {
            const TickType_t now = xTaskGetTickCount();
            if (static_cast<int32_t>(deadline - now) <= 0)
                break;
            if (xQueueReceive(_answers, &out, deadline - now) != pdTRUE)
                break;
            if ((out.data[0] & ~RESPONSE_FLAG) == cmd)
                return true;
        }
    }
    return false;
}

bool ControllerSlots::info(InfoAnswer &out) {
    const uint8_t request = CMD_INFO;
    Answer answer{};
    return transact(&request, 1, RESPONSE_TIMEOUT_MS, INFO_ATTEMPTS, answer) && decodeInfo(answer.data, answer.length, out);
}

// The application acts only with the machine idle (fork/docs/STM32-PORT.md 13.9). With a protocol mismatch the module does
// not drive the controller at all (Controller::updateControl()), so the controller is idle whatever the module's mode.
bool ControllerSlots::machineIdle() const {
    if (_controller->isUpdating())
        return false;
    if (_controller->getSystemInfo().protocolMismatch)
        return true;
    return _controller->getMode() == MODE_STANDBY && !_controller->isActive() && !_controller->isAutotuning();
}

void ControllerSlots::run() {
    GaggiMateClient *client = _controller->getClientController();
    while ((_uart = client->uartTransport()) == nullptr || !_uart->isConnected())
        vTaskDelay(pdMS_TO_TICKS(500));
    // The OTA channel is this task's from here on; upstream's UartOtaSender, which held it, is not used in this build
    // (GM_OTA_NO_CONTROLLER_UPDATE). Neither the application nor the bootloader sends on it unasked, so no frame for it is in
    // flight while its callback changes.
    _uart->onChannelData(UartTransport::CHANNEL_OTA, [this](const uint8_t *data, size_t length) { onData(data, length); });

    uint8_t bundled[SLOT_COUNT][MD5_LEN];
    for (uint8_t slot = 0; slot < SLOT_COUNT; ++slot)
        memcpy(bundled[slot], CONTROLLER_IMAGES[slot].md5, MD5_LEN);

    loadSpent();

    InfoAnswer state;
    Plan plan;
    bool reverted = false; // at most one switch back per start
    uint8_t busyRefusals = 0;
    while (nextPlan(bundled, state, plan, busyRefusals > 0)) {
        if (plan.kind == PlanKind::Revert && reverted) {
            note("slot %c still holds the only confirmed build after the switch back: nothing sent", slotName(plan.slot));
            return;
        }
        ActivateStep step = ActivateStep::Activate;
        if (plan.kind == PlanKind::Activate) {
            // An earlier start found this slot's activations used up. Ask nothing the controller would refuse.
            step = activateStep(state, plan.slot, _spent);
            if (step == ActivateStep::Stop) {
                note("slot %c: no activation left, and sending this build into it failed at an earlier start: not tried again "
                     "until the module carries another build",
                     slotName(plan.slot));
                return;
            }
            if (step == ActivateStep::Wait) {
                note("slot %c holds this build with no activation left, and slot %c runs on trial: nothing sent until the trial "
                     "has confirmed itself",
                     slotName(plan.slot), slotName(static_cast<uint8_t>(1 - plan.slot)));
                return;
            }
        }
        // Not while the module installs an image of its own: that ends in a restart, or releases the claim. Plan again then.
        if (!UpdateClaim::take()) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        // From here the controller resets, and its link drops, until the application answers again in followUp().
        _phase = Phase::Installing;
        // As upstream's update: the module shows "updating" and starts no process meanwhile (Controller::isReady()).
        PluginManager *plugins = _controller->getPluginManager();
        plugins->trigger("ota:update:start", "component", "controller");
        Outcome outcome;
        if (plan.kind == PlanKind::Revert)
            outcome = revert(plan.slot, state);
        else if (plan.kind == PlanKind::Activate)
            outcome = activateOrSend(plan.slot, state, step);
        else
            outcome = send(plan.slot, state.who);
        plugins->trigger("ota:update:end");
        UpdateClaim::release();
        if (outcome == Outcome::Busy) {
            if (!afterBusy(busyRefusals))
                return;
            continue; // plan again: the controller, or the machine's mode, may have changed meanwhile
        }
        if (plan.kind == PlanKind::Revert && outcome == Outcome::Done) {
            reverted = true;
            continue; // the confirmed build runs: plan again, and the trial's slot is the free one
        }
        // Also after a failure: an END whose answer was lost may still have installed the image, and a refused switch back
        // leaves the bootloader waiting until the follow-up's ABORT (T-79). A slot whose switch back was refused is not kept
        // as a SpentSlot: keepSpent() drops a record of a build the module does not carry, and each later start costs the
        // idle controller only a restart of a few seconds, until the trial confirms itself or has used its boots.
        followUp(followUpSlot(plan));
        return;
    }
}

// The application refused because the machine was not idle. Nothing was reset, and the controller still runs. With a
// protocol mismatch the module cannot see the machine, so it asks again after a growing wait, long enough to cover the
// controller's link-loss stop. False once the tries are used up.
bool ControllerSlots::afterBusy(uint8_t &refusals) {
    _phase = Phase::Checking; // no reset: a held startup mode waits only up to its limit again (StartupModeHold::LIMIT_MS)
    const uint32_t wait = busyRetryDelayMs(++refusals);
    if (wait == 0) {
        note("the controller was still busy after %u tries: nothing sent until the module's next start", refusals);
        return false;
    }
    note("the controller is busy: asking again in %lu s", static_cast<unsigned long>(wait / 1000));
    vTaskDelay(pdMS_TO_TICKS(wait));
    // The link-loss stop mutes the controller's link for 2 s (UartTransport::disconnect()): let it come back first.
    for (int i = 0; i < 20 && !_uart->isConnected(); ++i)
        vTaskDelay(pdMS_TO_TICKS(500));
    return true;
}

// INFO and planUpdate(), after waiting for Standby if the application has to act. False if there is nothing to send.
// `retry`: a try again after a busy refusal.
bool ControllerSlots::nextPlan(const uint8_t bundled[SLOT_COUNT][MD5_LEN], InfoAnswer &state, Plan &plan, bool retry) {
    bool waited = false;
    for (;;) {
        if (!info(state)) {
            if (retry)
                note("no answer to INFO after the busy refusal: nothing sent until the module's next start");
            else
                note("no answer to INFO: this controller cannot be updated over J1 (no slot build with a stage 2 receiver); "
                     "nothing sent");
            return false;
        }
        if (_spent.known && !keepSpent(_spent, state, bundled)) {
            note("slot %c was written since its activations ran out, or this module carries another build: forgotten (T-76)",
                 slotName(_spent.slot));
            forgetSpent();
        }
        plan = planUpdate(state, bundled);
        char running[9] = "-";
        const uint8_t current = static_cast<uint8_t>(1 - state.free);
        if (state.slots[current].valid)
            shortMd5(state.slots[current].md5, running);
        note("%s, bootloader v%lu, slot %c %s (%s), free slot %c; carrying %s",
             state.who == WHO_BOOTLOADER ? "bootloader waits" : "application runs",
             static_cast<unsigned long>(state.bootloaderVersion), slotName(current),
             state.slots[current].valid ? state.slots[current].version : "invalid", running, slotName(state.free),
             CONTROLLER_IMAGES_VERSION);
        if (plan.kind == PlanKind::UpToDate) {
            note("up to date");
            return false;
        }
        if (plan.kind == PlanKind::Rejected) {
            note("slot %c holds this build, rejected (reason %u, %u failed trials): not sent again (D7)", slotName(plan.slot),
                 state.slots[plan.slot].rejectReason, failedTrials(state.slots[plan.slot]));
            return false;
        }
        // Nothing runs while the bootloader waits; the application needs the machine idle.
        if (state.who == WHO_BOOTLOADER || machineIdle())
            return true;
        if (!waited)
            note("waiting for Standby before the update");
        waited = true;
        while (!machineIdle())
            vTaskDelay(pdMS_TO_TICKS(2000));
        // The controller may have changed meanwhile (a restart, another module): ask again.
    }
}

// PlanKind::Revert: the current build runs on trial and the free slot holds another build, the only confirmed one. A transfer
// would erase it before the new build had proved itself, and a bootloader before v3 lets it. So switch back to it with no
// transfer and wait for its application; the trial's slot is then the free one.
ControllerSlots::Outcome ControllerSlots::revert(uint8_t slot, const InfoAnswer &state) {
    const SlotInfo &target = state.slots[slot];
    note("slot %c runs on trial and slot %c holds the only confirmed build (%s): switching back to it first, so that the "
         "update never erases it",
         slotName(static_cast<uint8_t>(1 - slot)), slotName(slot), target.version);
    const Outcome switched = activate(slot, target.md5, state.who);
    if (switched == Outcome::Busy)
        return Outcome::Busy;
    if (switched != Outcome::Done)
        return Outcome::Failed;
    const unsigned long started = millis();
    while (millis() - started < FOLLOW_UP_MS) {
        vTaskDelay(pdMS_TO_TICKS(RESTART_POLL_MS));
        InfoAnswer now;
        if (!info(now) || now.who != WHO_APPLICATION)
            continue; // restarting, or the bootloader is busy
        if (now.running == slot)
            return Outcome::Done;
        note("slot %c runs after the switch back, not slot %c: nothing sent", slotName(now.running), slotName(slot));
        return Outcome::Failed;
    }
    note("no application answered within %lu minutes of the switch back: nothing sent", FOLLOW_UP_MS / 60000);
    return Outcome::Failed;
}

// `who` answered the INFO before it: only an application refuses as busy (refusalOf()).
ControllerSlots::Outcome ControllerSlots::activate(uint8_t slot, const uint8_t md5[MD5_LEN], uint8_t who) {
    uint8_t request[ACTIVATE_LEN];
    encodeActivate(slot, md5, request);
    Answer answer{};
    // The application resets into the bootloader without an answer; the bootloader answers the retransmit.
    if (!transact(request, sizeof(request), RESPONSE_TIMEOUT_MS, ATTEMPTS, answer)) {
        note("no answer to ACTIVATE");
        return Outcome::Failed;
    }
    if (status(answer.data) != STATUS_OK) {
        const Refusal refusal = refusalOf(answer.data, who);
        note("ACTIVATE refused: %s, reason %lu%s", statusName(status(answer.data)),
             static_cast<unsigned long>(value(answer.data)),
             refusal == Refusal::Busy               ? " (machine not idle)"
             : refusal == Refusal::NoActivationLeft ? " (no activation left)"
                                                    : "");
        if (refusal == Refusal::Busy)
            return Outcome::Busy;
        return refusal == Refusal::NoActivationLeft ? Outcome::NoActivationLeft : Outcome::Failed;
    }
    note("slot %c activated (sequence %lu); the controller restarts into it", slotName(slot),
         static_cast<unsigned long>(value(answer.data)));
    return Outcome::Done;
}

// PlanKind::Activate (13.9 step 3): switch to the confirmed copy in the free slot with no transfer. Once that slot's
// activation pairs are used up, send the build into it instead, once: the transfer writes the slot again, which renews them.
// `step` is activateStep() for what an earlier start found.
ControllerSlots::Outcome ControllerSlots::activateOrSend(uint8_t slot, const InfoAnswer &state, ActivateStep step) {
    uint8_t who = state.who;
    if (step == ActivateStep::Activate) {
        note("slot %c already holds this build, confirmed: switching to it with no transfer (D8)", slotName(slot));
        const Outcome outcome = activate(slot, CONTROLLER_IMAGES[slot].md5, who);
        if (outcome != Outcome::NoActivationLeft)
            return outcome;
        _spent = spentSlot(state, slot);
        saveSpent();
        // The bootloader refused without leaving (gm_boot_receiver_logic.h), so it takes a BEGIN at once.
        who = WHO_BOOTLOADER;
        if (activateStep(state, slot, _spent) != ActivateStep::Send) {
            note("slot %c runs on trial, and slot %c holds the only confirmed build: nothing sent until the trial has confirmed "
                 "itself",
                 slotName(static_cast<uint8_t>(1 - slot)), slotName(slot));
            return Outcome::Failed;
        }
        note("slot %c has no activation left: sending the build into it instead, which renews them", slotName(slot));
    } else {
        note("slot %c holds this build with no activation left, found at an earlier start: sending the build into it, which "
             "renews them",
             slotName(slot));
    }
    const Outcome outcome = send(slot, who);
    if (outcome == Outcome::Done) {
        forgetSpent();
    } else if (outcome != Outcome::Busy) {
        _spent.sendFailed = true;
        saveSpent();
        note("if slot %c still holds this build unchanged at the next start, it is left alone until this module carries "
             "another controller build",
             slotName(slot));
    }
    return outcome;
}

void ControllerSlots::loadSpent() {
    Preferences prefs;
    if (!prefs.begin(PREFS_NAMESPACE, false))
        return;
    if (prefs.getBytesLength("md5") == MD5_LEN) {
        _spent.known = true;
        _spent.slot = prefs.getUChar("slot", SLOT_NONE);
        _spent.seq = prefs.getULong("seq", 0);
        _spent.sendFailed = prefs.getBool("failed", false);
        prefs.getBytes("md5", _spent.md5, MD5_LEN);
    }
    prefs.end();
}

void ControllerSlots::saveSpent() {
    Preferences prefs;
    if (!prefs.begin(PREFS_NAMESPACE, false)) {
        ESP_LOGW(LOG_TAG, "Could not keep the used-up slot in the preferences");
        return;
    }
    prefs.putUChar("slot", _spent.slot);
    prefs.putULong("seq", _spent.seq);
    prefs.putBool("failed", _spent.sendFailed);
    prefs.putBytes("md5", _spent.md5, MD5_LEN); // last: a record without it is not read back
    prefs.end();
}

void ControllerSlots::forgetSpent() {
    _spent = SpentSlot{};
    Preferences prefs;
    if (!prefs.begin(PREFS_NAMESPACE, false))
        return;
    prefs.clear();
    prefs.end();
}

void ControllerSlots::sendAbort() {
    const uint8_t request = CMD_ABORT;
    Answer ignored{};
    transact(&request, 1, RESPONSE_TIMEOUT_MS, ATTEMPTS, ignored);
}

// As UartOtaSender::run(), with the image read straight from the module's flash.
ControllerSlots::Outcome ControllerSlots::send(uint8_t slot, uint8_t who) {
    const ControllerImage &image = CONTROLLER_IMAGES[slot];
    char md5[9];
    shortMd5(image.md5, md5);
    note("sending the slot %c build, %lu B, md5 %s...", slotName(slot), static_cast<unsigned long>(image.size), md5);
    const unsigned long started = millis();
    Answer answer{};
    uint8_t begin[BEGIN_LEN];
    begin[0] = CMD_BEGIN;
    putU32(begin + 1, image.size);
    memcpy(begin + 5, image.md5, MD5_LEN);
    // The application resets into the bootloader without an answer; the bootloader answers the retransmit (13.6, timing item 1).
    if (!transact(begin, sizeof(begin), RESPONSE_TIMEOUT_MS, ATTEMPTS, answer)) {
        note("no answer to BEGIN");
        return Outcome::Failed;
    }
    if (status(answer.data) != STATUS_OK) {
        const bool busy = refusalOf(answer.data, who) == Refusal::Busy;
        const bool lastConfirmed = status(answer.data) == STATUS_BEGIN_FAILED && value(answer.data) == REASON_LAST_CONFIRMED;
        note("BEGIN refused: %s, reason %lu%s", statusName(status(answer.data)), static_cast<unsigned long>(value(answer.data)),
             busy            ? " (machine not idle)"
             : lastConfirmed ? " (the free slot holds the only confirmed build)"
                             : "");
        return busy ? Outcome::Busy : Outcome::Failed;
    }
    uint32_t offset = 0;
    unsigned lastTenth = 0;
    while (offset < image.size) {
        const size_t length = std::min<size_t>(CHUNK_SIZE, image.size - offset);
        _tx[0] = CMD_DATA;
        putU32(_tx + 1, offset);
        memcpy(_tx + DATA_HEADER_LEN, image.data + offset, length);
        if (!transact(_tx, DATA_HEADER_LEN + length, RESPONSE_TIMEOUT_MS, ATTEMPTS, answer)) {
            note("the controller stopped answering at offset %lu", static_cast<unsigned long>(offset));
            sendAbort();
            return Outcome::Failed;
        }
        if (status(answer.data) == STATUS_BAD_OFFSET && value(answer.data) <= image.size) {
            ESP_LOGW(LOG_TAG, "Resyncing from %lu to %lu", static_cast<unsigned long>(offset),
                     static_cast<unsigned long>(value(answer.data)));
            offset = value(answer.data); // a resumed transfer, or a lost answer
            continue;
        }
        if (status(answer.data) != STATUS_OK) {
            note("DATA at %lu refused: %s, reason %lu", static_cast<unsigned long>(offset), statusName(status(answer.data)),
                 static_cast<unsigned long>(value(answer.data)));
            sendAbort();
            return Outcome::Failed;
        }
        offset = value(answer.data);
        const unsigned tenth = static_cast<unsigned>(10ull * offset / image.size);
        if (tenth != lastTenth) {
            lastTenth = tenth;
            ESP_LOGI(LOG_TAG, "Sent %u %%", tenth * 10);
        }
    }
    const uint8_t end = CMD_END;
    if (!transact(&end, 1, END_TIMEOUT_MS, ATTEMPTS, answer)) {
        note("no answer to END; INFO will tell");
        return Outcome::Failed;
    }
    if (status(answer.data) != STATUS_OK) {
        note("the controller refused the image: %s, reason %lu", statusName(status(answer.data)),
             static_cast<unsigned long>(value(answer.data)));
        return Outcome::Failed;
    }
    note("the controller verified the image in %lu s and restarts into slot %c, on trial", (millis() - started) / 1000,
         slotName(slot));
    return Outcome::Done;
}

// 13.9 step 5: a trial confirms itself after 60 s with the module (13.5), or is rejected after 3 crashes or 10 boots (13.4).
void ControllerSlots::followUp(uint8_t slot) {
    const unsigned long started = millis();
    bool abortSent = false;
    bool pausing = false; // FollowUpStep::Pause: the next INFO waits until the bootloader could have given up
    while (millis() - started < FOLLOW_UP_MS) {
        // Until an application answers, ask often: a held startup mode waits for that, not for the confirm. A bootloader that
        // waits is left alone for longer than its give-up.
        vTaskDelay(pdMS_TO_TICKS(pausing                              ? BOOTLOADER_PAUSE_MS
                                 : _phase.load() == Phase::Installing ? RESTART_POLL_MS
                                                                      : FOLLOW_UP_INTERVAL_MS));
        const bool wasPausing = pausing;
        pausing = false;
        InfoAnswer state;
        if (!info(state))
            continue; // restarting, or the bootloader is busy
        if (state.who == WHO_APPLICATION)
            decided(); // the installed build, or the one still running after a refusal or revert: the machine may leave Standby
        // Asking would keep a bootloader that waits after a failure in its update mode, with the machine stopped.
        switch (followUpStep(state, abortSent)) {
        case FollowUpStep::Ask:
            break;
        case FollowUpStep::Abort:
            note("the bootloader still waits: ABORT, so that it starts the slot it holds now rather than 30 s after the last "
                 "request");
            sendAbort();
            abortSent = true;
            break;
        case FollowUpStep::Pause:
            if (!wasPausing)
                note(abortSent ? "the bootloader still waits after the ABORT: no INFO for %lu s at a time, so that it gives up "
                                 "if it can"
                               : "the bootloader waits with no slot it can start: no INFO for %lu s at a time",
                     BOOTLOADER_PAUSE_MS / 1000);
            pausing = true;
            break;
        }
        const SlotInfo &target = state.slots[slot];
        if (target.valid && target.rejected) {
            note("slot %c was rejected (reason %u, %u failed trials); slot %c runs", slotName(slot), target.rejectReason,
                 failedTrials(target), slotName(state.running));
            return;
        }
        if (state.who == WHO_APPLICATION && state.running == slot && target.confirmed) {
            note("slot %c runs %s, confirmed", slotName(slot), target.version);
            return;
        }
    }
    note("slot %c not confirmed within %lu minutes", slotName(slot), FOLLOW_UP_MS / 60000);
}

#endif // GM_CONTROLLER_SLOTS
