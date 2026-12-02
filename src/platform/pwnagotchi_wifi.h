// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace platform::wireless {
struct PwnagotchiObservation {
    std::string mac, name, version;
    int frequency_mhz{}, rssi{}, pwnd_total{}, uptime_seconds{};
    bool has_rssi{}, deauth{};
    uint32_t beacons{}, last_seen_ms{};
};

// Recognize the firmware's Pwnagotchi beacon address and bounded JSON status.
bool parse_pwnagotchi_beacon(const uint8_t* bytes, std::size_t size, PwnagotchiObservation& out);
}
