#pragma once
// T-33. Host stand-in for test_frozen_link only: PlatformIO puts a suite's own folder on that suite's include path.
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
