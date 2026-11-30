// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "wifi_security.h"

namespace platform::wireless {
enum class FrameKind : uint8_t {
    Beacon, Probe, Deauth, Eapol, RemoteId, Pineapple, Sae, Data, Association,
    Authentication, Action, Control, Other, Count
};
const char* frame_kind_label(FrameKind kind);
uint32_t frame_kind_bit(FrameKind kind);
bool monitor_header(const uint8_t* bytes, std::size_t size, std::size_t& header,
                    int& frequency, int& rssi, bool& has_rssi);
struct EapolEvidence {
    unsigned message{};
    uint64_t replay{};
    std::array<uint8_t, 32> nonce{};
    bool pmkid{};
};
struct HandshakeState {
    void observe(const EapolEvidence& evidence, bool client_transmitted);
    unsigned stage{};
    uint64_t first_replay{};
    std::array<uint8_t, 32> anonce{};
    bool complete{};
    bool pmkid_seen{};
};
enum class StationEvidence : uint8_t { Downlink, Probe, Authentication, Association, Data };
const char* station_evidence_label(StationEvidence evidence);
struct StationObservation {
    std::string mac;
    std::string bssid;
    int frequency_mhz{};
    int rssi{};
    bool has_rssi{};
    bool transmitted{};
    StationEvidence evidence{StationEvidence::Probe};
};
struct StationRecord {
    std::string mac, vendor, bssid;
    int frequency_mhz{}, rssi{};
    bool has_rssi{};
    StationEvidence evidence{StationEvidence::Downlink};
    uint32_t frames{}, last_seen{};
};
bool merge_station(std::vector<StationRecord>& records, const StationObservation& observation,
                   uint32_t now, std::size_t limit = 512,
                   std::size_t protected_index = static_cast<std::size_t>(-1));
struct FrameObservation {
    std::string bssid;
    std::string client;
    std::string ssid;
    std::string raw_ssid;
    std::string security;
    SecurityInfo security_info;
    int frequency_mhz{};
    int advertised_frequency_mhz{};
    int rssi{};
    bool has_rssi{};
    bool client_transmitted{};
    StationEvidence station_evidence{StationEvidence::Downlink};
    bool beacon{};
    bool beacon_frame{};
    bool hidden_ssid{};
    uint16_t beacon_interval{100};
    uint16_t capability{0x0031};
    EapolEvidence eapol;
};

struct ProbeRequestObservation {
    std::string ssid;
    std::string raw_ssid;
    std::string station;
    int frequency_mhz{};
    int rssi{};
    bool has_rssi{};
    bool wildcard{};
};

struct ProbeRequestRecord {
    std::string ssid;
    std::string raw_ssid;
    std::string last_station;
    uint32_t requests{};
    int frequency_mhz{};
    int rssi{};
    bool has_rssi{};
    bool wildcard{};
};

struct FrameSummary {
    std::string type;
    FrameKind kind{FrameKind::Other};
    std::string sender;
    std::string receiver;
    int frequency_mhz{};
    int rssi{};
    bool has_rssi{};
};

// Extract only the MAC header for the live, address-filtered frame feed.
bool parse_frame_summary(const uint8_t* bytes, std::size_t size, FrameSummary& out);
bool frame_matches_target(const FrameSummary& frame, std::string_view mac, int frequency_mhz);

// Parse a probe request into the SSID inventory used by the future Karma workflow.
bool parse_probe_request(const uint8_t* bytes, std::size_t size, ProbeRequestObservation& out);
bool merge_probe_request(std::vector<ProbeRequestRecord>& records,
                         const ProbeRequestObservation& observation,
                         std::size_t limit = 256);

// Parse only 802.11 header and management tags. Payload bytes are never retained.
bool parse_monitor_frame(const uint8_t* bytes, std::size_t size, FrameObservation& out);
}
