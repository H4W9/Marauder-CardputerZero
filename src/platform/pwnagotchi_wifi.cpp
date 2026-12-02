// SPDX-License-Identifier: AGPL-3.0-only
#include "pwnagotchi_wifi.h"
#include "raw_wifi.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <string_view>

namespace platform::wireless {
namespace {
constexpr std::array<uint8_t, 6> signature{{0xde, 0xad, 0xbe, 0xef, 0xde, 0xad}};

std::size_t value_at(std::string_view json, std::string_view key) {
    const auto found = json.find(key);
    if (found == json.npos) return json.npos;
    auto colon = json.find(':', found + key.size());
    if (colon == json.npos) return colon;
    do { ++colon; } while (colon < json.size() && std::isspace(static_cast<unsigned char>(json[colon])));
    return colon;
}
std::string string_value(std::string_view json, std::string_view key) {
    auto pos = value_at(json, key);
    if (pos == json.npos || pos >= json.size() || json[pos++] != '"') return {};
    std::string value;
    for (; pos < json.size() && value.size() < 48; ++pos) {
        if (json[pos] == '"') return value;
        if (json[pos] == '\\' && pos + 1 < json.size()) ++pos;
        if (static_cast<unsigned char>(json[pos]) < 32) return {};
        value += json[pos];
    }
    return {};
}
int number_value(std::string_view json, std::string_view key) {
    auto pos = value_at(json, key);
    if (pos == json.npos) return -1;
    int value = 0;
    const auto start = pos;
    while (pos < json.size() && std::isdigit(static_cast<unsigned char>(json[pos]))) {
        const int digit = json[pos++] - '0';
        if (value > 100000000) return -1;
        value = value * 10 + digit;
    }
    return pos == start ? -1 : value;
}
}

bool parse_pwnagotchi_beacon(const uint8_t* bytes, std::size_t size, PwnagotchiObservation& out) {
    out = {};
    if (!bytes) return false;
    std::size_t header{};
    if (!monitor_header(bytes, size, header, out.frequency_mhz, out.rssi, out.has_rssi) ||
        size - header < 37 || bytes[header] != 0x80 || bytes[header + 1] != 0 ||
        std::memcmp(bytes + header + 10, signature.data(), signature.size()) != 0) return false;
    const std::string_view body(reinterpret_cast<const char*>(bytes + header + 36), size - header - 36);
    const auto open = body.find('{');
    const auto close = body.rfind('}');
    if (open == body.npos || close == body.npos || close <= open || close - open > 2048) return false;
    const auto json = body.substr(open, close - open + 1);
    out.name = string_value(json, "\"name\"");
    out.pwnd_total = number_value(json, "\"pwnd_tot\"");
    if (out.name.empty() || out.pwnd_total < 0) return false;
    out.version = string_value(json, "\"version\"");
    out.uptime_seconds = std::max(0, number_value(json, "\"uptime\""));
    const auto deauth = value_at(json, "\"deauth\"");
    out.deauth = deauth != json.npos && json.substr(deauth, 4) == "true";
    out.mac = "DE:AD:BE:EF:DE:AD";
    out.beacons = 1;
    return true;
}
}
