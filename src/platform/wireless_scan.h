/*
 * SPDX-License-Identifier: AGPL-3.0-only
 */

#pragma once
#include "raw_wifi.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace platform::wireless {

enum class ConnectionUse { Idle, Connected, Hotspot, Unknown };
ConnectionUse connection_use(const std::string& interface_name);

struct WifiNetwork {
    struct Client {
        std::string mac;
        std::string vendor;
        int rssi{};
        bool has_rssi{};
        unsigned frames{};
        HandshakeState handshake;
    };
    std::string bssid;
    std::string ssid;
    int channel{0};
    int frequency_mhz{0};
    int signal_percent{0};
    std::string security;
    SecurityInfo security_info;
    std::string vendor{};
    int rssi{0};
    bool has_rssi{};
    unsigned frames{};
    std::uint32_t last_seen{};
    std::vector<Client> clients;
    bool channel_advertised{false};
    bool beacon_ssid_hidden{};
    uint16_t beacon_interval{100};
    uint16_t capability{0x0031};
    std::string raw_ssid;
};

struct WifiScanResult {
    std::vector<WifiNetwork> networks;
    std::string error;
};

bool parse_access_point(std::string_view reply, WifiNetwork& ap);
std::string vendor_for_mac(const std::string& address);
WifiScanResult scan_wifi_networks(const std::string& interface_name,
                                 const std::function<void(WifiNetwork)>& discovered = {});

} // namespace platform::wireless
