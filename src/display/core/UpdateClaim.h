#ifndef UPDATE_CLAIM_H
#define UPDATE_CLAIM_H

#include <atomic>

// Fork (pvyleta/gaggimate): one writer at a time, either an install of the module by its tag (WebUIPlugin) or the controller
// update at start (ControllerSlots). Both show as "updating" through ota:update:start and ota:update:end, which set a plain
// flag: without a claim one could end it under the other, or restart the module while it writes the controller.
// Pure, no Arduino: test/test_ota_install_tag.
class UpdateClaim {
  public:
    // True if the claim was free and is now the caller's, who releases it.
    static bool take() {
        bool free = false;
        return held().compare_exchange_strong(free, true);
    }
    static void release() { held().store(false); }

  private:
    static std::atomic<bool> &held() {
        static std::atomic<bool> flag{false};
        return flag;
    }
};

#endif // UPDATE_CLAIM_H
