#include "UartOtaSender.h"
#include <algorithm>
#include <cstring>
#include <esp_log.h>

using namespace gm_uart_ota;

UartOtaSender::~UartOtaSender() {
    _transport.onChannelData(UartTransport::CHANNEL_OTA, nullptr);
    if (_responses)
        vQueueDelete(_responses);
}

bool UartOtaSender::begin() {
    if (_responses == nullptr)
        _responses = xQueueCreate(4, sizeof(Answer));
    if (_responses == nullptr) {
        ESP_LOGE(LOG_TAG, "Failed to allocate response queue; controller updates disabled");
        return false;
    }
    _transport.onChannelData(UartTransport::CHANNEL_OTA, [this](const uint8_t *data, size_t length) { onData(data, length); });
    return true;
}

void UartOtaSender::onData(const uint8_t *data, size_t length) {
    if (length < RESPONSE_LEN || (data[0] & RESPONSE_FLAG) == 0)
        return;
    static Answer answer; // the transport's loop() thread is the only caller
    answer.length = static_cast<uint16_t>(std::min(length, MAX_ANSWER));
    memcpy(answer.data, data, answer.length);
    xQueueSend(_responses, &answer, 0); // request() drains stale entries, so dropping on a full queue is fine
}

bool UartOtaSender::request(const uint8_t *data, size_t length, Answer &out, uint8_t retries, unsigned long timeoutMs) {
    if (_responses == nullptr)
        return false;
    const uint8_t cmd = data[0];
    for (uint8_t attempt = 0; attempt <= retries; attempt++) {
        if (attempt > 0)
            ESP_LOGW(LOG_TAG, "No response to 0x%02x, retry %u/%u", cmd, attempt, retries);
        xQueueReset(_responses); // anything queued belongs to an earlier, already settled request
        if (!_transport.sendOn(UartTransport::CHANNEL_OTA, data, length)) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        const TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeoutMs);
        for (;;) {
            const TickType_t now = xTaskGetTickCount();
            if (static_cast<int32_t>(deadline - now) <= 0)
                break;
            if (xQueueReceive(_responses, &out, deadline - now) != pdTRUE)
                break;
            if ((out.data[0] & ~RESPONSE_FLAG) == cmd)
                return true;
        }
    }
    return false;
}

void UartOtaSender::abort() {
    const uint8_t abortRequest = CMD_ABORT;
    Answer ignored;
    request(&abortRequest, 1, ignored);
}

bool UartOtaSender::run(uint32_t size, const uint8_t md5[MD5_LEN], const ReadFn &read, const ProgressFn &progress) {
    if (_responses == nullptr || size == 0) {
        ESP_LOGE(LOG_TAG, "Not initialised or empty image");
        return false;
    }
    if (!isLinkUp()) {
        ESP_LOGE(LOG_TAG, "Controller not connected");
        return false;
    }
    Result result;
    return transfer(size, md5, read, progress, result);
}

bool UartOtaSender::transfer(uint32_t size, const uint8_t md5[MD5_LEN], const ReadFn &read, const ProgressFn &progress,
                             Result &result) {
    Answer &r = result.answer;
    uint8_t beginReq[BEGIN_LEN];
    beginReq[0] = CMD_BEGIN;
    putU32(beginReq + 1, size);
    memcpy(beginReq + 5, md5, MD5_LEN);
    result.command = CMD_BEGIN;
    result.offset = 0;
    result.answered = request(beginReq, sizeof(beginReq), r);
    if (!result.answered || r.status() != STATUS_OK) {
        ESP_LOGE(LOG_TAG, "Controller refused the update (status %u, value %u)", r.status(), static_cast<unsigned>(r.value()));
        return false;
    }
    ESP_LOGI(LOG_TAG, "Sending %u bytes to the controller", static_cast<unsigned>(size));

    uint32_t offset = 0;
    progress(0, size);
    result.command = CMD_DATA;
    while (offset < size) {
        const size_t len = std::min<size_t>(CHUNK_SIZE, size - offset);
        result.offset = offset;
        _txBuf[0] = CMD_DATA;
        putU32(_txBuf + 1, offset);
        if (read(offset, _txBuf + DATA_HEADER_LEN, len) != len) {
            ESP_LOGE(LOG_TAG, "Could not read image at offset %u", static_cast<unsigned>(offset));
            abort();
            return false;
        }
        result.answered = request(_txBuf, DATA_HEADER_LEN + len, r);
        if (!result.answered) {
            ESP_LOGE(LOG_TAG, "Controller stopped responding at offset %u", static_cast<unsigned>(offset));
            abort();
            return false;
        }
        if (r.status() == STATUS_BAD_OFFSET && r.value() <= size) {
            // Controller is somewhere else in the image (e.g. we missed an ACK twice); pick up where it is.
            ESP_LOGW(LOG_TAG, "Resyncing from %u to %u", static_cast<unsigned>(offset), static_cast<unsigned>(r.value()));
            offset = r.value();
            continue;
        }
        if (r.status() != STATUS_OK) {
            ESP_LOGE(LOG_TAG, "Write failed at offset %u (status %u, value %u)", static_cast<unsigned>(offset), r.status(),
                     static_cast<unsigned>(r.value()));
            abort();
            return false;
        }
        offset = r.value();
        progress(offset, size);
    }

    const uint8_t endReq = CMD_END;
    result.command = CMD_END;
    result.offset = offset;
    result.answered = request(&endReq, 1, r, MAX_RETRIES, END_TIMEOUT_MS);
    if (!result.answered) {
        ESP_LOGE(LOG_TAG, "No response to END; controller state unknown");
        return false;
    }
    if (r.status() != STATUS_OK) {
        ESP_LOGE(LOG_TAG, "Controller rejected the image (status %u, error %u)", r.status(), static_cast<unsigned>(r.value()));
        return false;
    }
    ESP_LOGI(LOG_TAG, "Controller verified the image and is rebooting");
    return true;
}
