#ifndef AP_NAME_H
#define AP_NAME_H

#include <cstdint>
#include <cstdio>

// The name of a device's own Wi-Fi network, with the last 4 hex digits of its MAC address: "GaggiMate-1A2B". Each device
// makes its own password, and a phone that saved one device's network could not join a second one of the same name (#528).
// Pure, no Arduino: test/fork/test_ap_name.
namespace ap_name {

constexpr size_t MAX_BYTES = 33; // an SSID's 32 characters and the end of the string

// `mac` is ESP.getEfuseMac(): the MAC's first byte is the lowest one.
inline void format(char (&out)[MAX_BYTES], const char *base, uint64_t mac) {
    snprintf(out, sizeof(out), "%.27s-%02X%02X", base, static_cast<unsigned>((mac >> 32) & 0xFF),
             static_cast<unsigned>((mac >> 40) & 0xFF));
}

} // namespace ap_name

#endif // AP_NAME_H
