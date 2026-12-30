// Host shim for esp_log.h: ESP_LOG* print to stderr.
#pragma once

#include <stdio.h>

typedef enum { ESP_LOG_NONE, ESP_LOG_ERROR, ESP_LOG_WARN, ESP_LOG_INFO, ESP_LOG_DEBUG, ESP_LOG_VERBOSE } esp_log_level_t;

#ifdef GM_DISPLAY_LOG // the fork's: the lines also go into the display's own log (fork/display/DisplayLog.cpp)
int gm_sim_log_printf(const char *format, ...) __attribute__((format(printf, 1, 2)));
#define GM_SIM_LOG_PRINTF(...) gm_sim_log_printf(__VA_ARGS__)
#else
#define GM_SIM_LOG_PRINTF(...) fprintf(stderr, __VA_ARGS__)
#endif

// The firmware's tag is sometimes an Arduino String (e.g. a static LOG_TAG), so
// don't feed it to printf %s — drop the tag and just print the message.
#define ESP_LOGE(tag, fmt, ...)                                                                                                  \
    do {                                                                                                                         \
        (void)(tag);                                                                                                             \
        GM_SIM_LOG_PRINTF("[E] " fmt "\n", ##__VA_ARGS__);                                                                       \
    } while (0)
#define ESP_LOGW(tag, fmt, ...)                                                                                                  \
    do {                                                                                                                         \
        (void)(tag);                                                                                                             \
        GM_SIM_LOG_PRINTF("[W] " fmt "\n", ##__VA_ARGS__);                                                                       \
    } while (0)
#define ESP_LOGI(tag, fmt, ...)                                                                                                  \
    do {                                                                                                                         \
        (void)(tag);                                                                                                             \
        GM_SIM_LOG_PRINTF("[I] " fmt "\n", ##__VA_ARGS__);                                                                       \
    } while (0)
#define ESP_LOGD(tag, fmt, ...) ((void)0)
#define ESP_LOGV(tag, fmt, ...) ((void)0)

static inline void esp_log_level_set(const char *tag, esp_log_level_t level) {
    (void)tag;
    (void)level;
}
