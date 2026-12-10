#include "SimJ1.h"

#include <UartLog.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

using namespace gm_uart_ota;

namespace {
constexpr uint32_t CONFIRM_AFTER_MS = 3000; // 60 s on the machine
}

int SimPipeStream::read() {
    if (_rx.empty())
        return -1;
    const int byte = _rx.front();
    _rx.pop_front();
    return byte;
}

size_t SimPipeStream::write(uint8_t byte) {
    _tx.push_back(byte);
    return 1;
}

size_t SimPipeStream::write(const uint8_t *data, size_t length) {
    _tx.insert(_tx.end(), data, data + length);
    return length;
}

SimJ1::SimJ1() {
    SlotInfo &a = _info.slots[0];
    a.valid = true;
    a.confirmed = true;
    a.seq = 1;
    a.size = 16 * 1024;
    a.md5[0] = 0x01;
    snprintf(a.version, sizeof(a.version), "sim-old");
    _info.running = 0;
    _info.free = 1;
    _info.bootloaderVersion = 3;
    _module.begin();
    _controller.begin();
    _controller.onChannelData(UartTransport::CHANNEL_OTA, [this](const uint8_t *data, size_t length) { onOta(data, length); });
    _controller.onChannelData(UartTransport::CHANNEL_LOG, [this](const uint8_t *data, size_t length) { onLog(data, length); });
    log("controller starts, slot A");
}

void SimJ1::loop() {
    _controller.loop();
    _module.loop();
    if (_trialSince != 0 && millis() - _trialSince >= CONFIRM_AFTER_MS) {
        _trialSince = 0;
        _info.slots[_info.running].confirmed = true;
        log("slot %c confirmed", 'A' + _info.running);
    }
    sendLog();
}

void SimJ1::answer(uint8_t cmd, uint8_t status, uint32_t value) {
    uint8_t out[RESPONSE_LEN];
    putResponse(out, cmd, status, value);
    _controller.sendOn(UartTransport::CHANNEL_OTA, out, sizeof(out));
}

void SimJ1::answerInfo() {
    uint8_t out[INFO_RESPONSE_LEN];
    const size_t length = encodeInfo(_info, out, sizeof(out));
    _controller.sendOn(UartTransport::CHANNEL_OTA, out, length);
}

void SimJ1::onOta(const uint8_t *data, size_t length) {
    if (_info.who == WHO_BOOTLOADER) {
        bootloader(data, length);
        return;
    }
    uint8_t out[RESPONSE_LEN];
    switch (appAction(data, length, out)) {
    case AppAction::Ignore:
        return;
    case AppAction::Answer:
        _controller.sendOn(UartTransport::CHANNEL_OTA, out, sizeof(out));
        return;
    case AppAction::Info:
        answerInfo();
        return;
    case AppAction::EnterBootloader: // no answer: the bootloader answers the retransmit
        log("update asked for: into the bootloader");
        _info.who = WHO_BOOTLOADER;
        _info.running = SLOT_NONE;
        return;
    }
}

void SimJ1::bootloader(const uint8_t *data, size_t length) {
    const uint8_t slot = _info.free;
    switch (data[0]) {
    case CMD_INFO:
        answerInfo();
        return;
    case CMD_BEGIN:
        _size = getU32(data + 1);
        memcpy(_md5, data + 5, MD5_LEN);
        _offset = 0;
        _info.slots[slot] = SlotInfo{};
        answer(CMD_BEGIN, STATUS_OK, 0);
        return;
    case CMD_DATA:
        if (getU32(data + 1) == _offset)
            _offset += static_cast<uint32_t>(length - DATA_HEADER_LEN);
        answer(CMD_DATA, STATUS_OK, _offset);
        return;
    case CMD_END: {
        answer(CMD_END, STATUS_OK, _offset);
        SlotInfo &written = _info.slots[slot];
        written.valid = true;
        written.seq = _info.slots[1 - slot].seq + 1;
        written.size = _size;
        memcpy(written.md5, _md5, MD5_LEN);
        snprintf(written.version, sizeof(written.version), "sim-new");
        _info.who = WHO_APPLICATION;
        _info.running = slot;
        _info.free = static_cast<uint8_t>(1 - slot);
        _trialSince = millis() | 1;
        log("controller starts, slot %c, on trial", 'A' + slot);
        return;
    }
    default:
        answer(data[0], data[0] == CMD_ABORT ? STATUS_OK : STATUS_BAD_STATE, 0);
        return;
    }
}

void SimJ1::onLog(const uint8_t *data, size_t length) {
    if (length >= 1 && data[0] == gm_uart_log::MSG_SUBSCRIBE)
        _subscribed = true;
    else if (length > 1 && data[0] == gm_uart_log::MSG_CONSOLE)
        log("console: %.*s", static_cast<int>(length - 1), reinterpret_cast<const char *>(data + 1));
}

void SimJ1::log(const char *fmt, ...) {
    char text[120];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    char line[160];
    snprintf(line, sizeof(line), "[%lu][I][sim] %s\r\n", millis(), text);
    _log += line;
}

void SimJ1::sendLog() {
    if (!_subscribed || _log.empty() || millis() - _logSentAt < gm_uart_log::TEXT_INTERVAL_MS)
        return;
    const size_t length = std::min(_log.size(), gm_uart_log::MAX_TEXT);
    uint8_t frame[gm_uart_log::TEXT_HEADER_LEN + gm_uart_log::MAX_TEXT];
    const size_t frameLength = gm_uart_log::encodeText(frame, sizeof(frame), _logSeq, 0, _log.data(), length);
    if (_controller.sendOn(UartTransport::CHANNEL_LOG, frame, frameLength)) {
        ++_logSeq;
        _logSentAt = millis();
        _log.erase(0, length);
    }
}
