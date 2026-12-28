#ifndef APSSID_H
#define APSSID_H

#include <Arduino.h>
#include <display/config.h>
#ifdef GM_AP_NAME_PER_DEVICE
#include <ApName.h> // fork/display
#endif

// The name of the device's own network, for the access point and wherever that name is shown.
inline String apSsid() {
#ifdef GM_AP_NAME_PER_DEVICE
    char name[ap_name::MAX_BYTES];
    ap_name::format(name, WIFI_AP_SSID, ESP.getEfuseMac());
    return String(name);
#else
    return String(WIFI_AP_SSID);
#endif
}

#endif // APSSID_H
