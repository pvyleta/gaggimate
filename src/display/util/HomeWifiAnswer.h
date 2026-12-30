#ifndef HOMEWIFIANSWER_H
#define HOMEWIFIANSWER_H

#include <WiFi.h>

#ifdef CONFIG_IDF_TARGET_ESP32S3
#include <atomic>
#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include <lwip/etharp.h>
#include <lwip/netif.h>
#include <lwip/tcpip.h>

// Does the home Wi-Fi answer? ask() sends the router an ARP request, which every router has to answer, unlike a ping. Any
// frame sent to the display alone counts as an answer, so a network whose router is off still counts while somebody on it
// uses the display.
class HomeWifiAnswer {
  public:
    void ask() {
        state().frames = 0;
        asked = WiFi.status() == WL_CONNECTED;
        noRouter = static_cast<uint32_t>(WiFi.gatewayIP()) == 0;
        esp_netif_t *station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (asked && !noRouter && station != nullptr)
            tcpip_try_callback(request, station); // lwIP's tables belong to its own task
    }

    // Since the last ask().
    bool answered() const {
        return asked && WiFi.status() == WL_CONNECTED && (noRouter || !state().counting || state().frames > 0);
    }

  private:
    struct State {
        std::atomic<uint32_t> frames{0};  // sent to the display alone, since the last ask()
        std::atomic<bool> counting{true}; // false: another input is in place, so a silent network can't be told
    };
    static State &state() {
        static State instance;
        return instance;
    }

    static void request(void *station) {
        auto *netif = static_cast<struct netif *>(esp_netif_get_netif_impl(static_cast<esp_netif_t *>(station)));
        if (netif == nullptr || !netif_is_up(netif) || !netif_is_link_up(netif))
            return;
        if (netif->input == tcpip_input) // a new start of the station sets it back
            netif->input = countFrame;
        state().counting = netif->input == countFrame;
        if (state().counting)
            etharp_request(netif, netif_ip4_gw(netif));
    }

    // Runs in the Wi-Fi task for every frame received, in front of lwIP's own input.
    static err_t countFrame(struct pbuf *p, struct netif *netif) {
        const auto *destination = static_cast<const uint8_t *>(p->payload);
        if (p->len >= SIZEOF_ETH_HDR && (destination[0] & 1) == 0) // neither broadcast nor multicast
            state().frames++;
        return tcpip_input(p, netif);
    }

    bool asked = false;
    bool noRouter = false;
};
#else
// Without the chip's network stack a joined network counts as one that answers, except in a simulator that says otherwise.
class HomeWifiAnswer {
  public:
    void ask() {}
    bool answered() const {
#ifdef GAGGIMATE_SIM
        return WiFi.status() == WL_CONNECTED && WiFi.simAnswers();
#else
        return WiFi.status() == WL_CONNECTED;
#endif
    }
};
#endif

#endif // HOMEWIFIANSWER_H
