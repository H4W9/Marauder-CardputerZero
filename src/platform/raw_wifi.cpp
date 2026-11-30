// SPDX-License-Identifier: AGPL-3.0-only
#include "raw_wifi.h"
#include "remote_id_wifi.h"
#include "pineapple_wifi.h"
#include <algorithm>
#include <cstdio>
#include <limits>

namespace platform::wireless {
namespace {
unsigned le16(const uint8_t* p) { return unsigned(p[0]) | (unsigned(p[1]) << 8); }
unsigned le32(const uint8_t* p) { return le16(p) | (le16(p + 2) << 16); }
unsigned be16(const uint8_t* p) { return (unsigned(p[0]) << 8) | p[1]; }
std::size_t aligned(std::size_t n, std::size_t alignment) { return (n + alignment - 1) & ~(alignment - 1); }
bool individual(const uint8_t* mac) {
    if (mac[0] & 1) return false;
    return std::any_of(mac, mac + 6, [](uint8_t b) { return b != 0; });
}
std::string address(const uint8_t* mac) {
    char text[18];
    std::snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return text;
}
bool eapol_key(const uint8_t* frame, std::size_t length, unsigned control, EapolEvidence& out) {
    const unsigned subtype = (control >> 4) & 15;
    const std::size_t payload = 24 + ((control & 0x0300) == 0x0300 ? 6 : 0) +
        ((subtype & 8) ? 2 : 0) + ((subtype & 8) && (control & 0x8000) ? 4 : 0);
    if ((control & 0x4000) || payload + 12 > length ||
        frame[payload] != 0xAA || frame[payload + 1] != 0xAA || frame[payload + 2] != 3 ||
        frame[payload + 6] != 0x88 || frame[payload + 7] != 0x8E) return false;
    const auto* key = frame + payload + 8;
    const auto available = length - payload - 8;
    if (key[1] != 3 || available < 99) return true;
    const auto eapol_length = be16(key + 2);
    if (eapol_length < 95 || eapol_length + 4 > available ||
        (key[4] != 2 && key[4] != 254)) return true;
    const auto data_length = be16(key + 97);
    if (99 + data_length > eapol_length + 4) return true;
    const auto info = be16(key + 5);
    const bool pairwise = info & 0x0008, install = info & 0x0040;
    const bool ack = info & 0x0080, mic = info & 0x0100, secure = info & 0x0200;
    if (pairwise && !(info & (0x0400 | 0x0800 | 0x2000))) {
        const bool from_ap = (control & 0x0300) == 0x0200;
        const bool from_client = (control & 0x0300) == 0x0100;
        if (from_ap && ack && !mic && !install) out.message = 1;
        else if (from_client && !ack && mic && !secure && !install) out.message = 2;
        else if (from_ap && ack && mic && install) out.message = 3;
        else if (from_client && !ack && mic && secure && !install) out.message = 4;
        for (unsigned i = 0; i < 8; ++i) out.replay = (out.replay << 8) | key[9 + i];
        std::copy_n(key + 17, out.nonce.size(), out.nonce.begin());
    }
    const auto end = 99 + data_length;
    for (std::size_t pos = 99; pos + 2 <= end;) {
        const auto item_length = key[pos + 1];
        if (pos + 2 + item_length > end) break;
        if (pairwise && key[pos] == 221 && item_length >= 20 && key[pos + 2] == 0 &&
            key[pos + 3] == 0x0F && key[pos + 4] == 0xAC && key[pos + 5] == 4)
            out.pmkid = true;
        pos += 2 + item_length;
    }
    return true;
}

bool radiotap(const uint8_t* bytes, std::size_t size, std::size_t& header,
              int& frequency, int& rssi, bool& has_rssi, bool* trailing_fcs = nullptr) {
    if (!bytes || size < 8 || bytes[0] != 0) return false;
    header = le16(bytes + 2);
    if (header < 8 || header > size) return false;
    std::size_t bitmap_end = 4;
    unsigned present = 0;
    do {
        if (bitmap_end + 4 > header) return false;
        present = le32(bytes + bitmap_end);
        bitmap_end += 4;
    } while (present & (1u << 31));
    const unsigned first = le32(bytes + 4);
    if (trailing_fcs) *trailing_fcs = false;
    std::size_t cursor = bitmap_end;
    constexpr unsigned widths[] = {8, 1, 1, 4, 2, 1};
    constexpr unsigned alignments[] = {8, 1, 1, 2, 2, 1};
    for (unsigned bit = 0; bit <= 5; ++bit) {
        if (!(first & (1u << bit))) continue;
        cursor = aligned(cursor, alignments[bit]);
        if (cursor + widths[bit] > header) return false;
        if (bit == 1 && trailing_fcs) *trailing_fcs = (bytes[cursor] & 0x10) != 0;
        if (bit == 3) frequency = static_cast<int>(le16(bytes + cursor));
        if (bit == 5) { rssi = static_cast<int8_t>(bytes[cursor]); has_rssi = true; }
        cursor += widths[bit];
    }
    return true;
}
}

void HandshakeState::observe(const EapolEvidence& evidence, bool client_transmitted) {
    pmkid_seen |= evidence.pmkid;
    if (evidence.message == 1 && !client_transmitted) {
        if (stage && (first_replay != evidence.replay || anonce != evidence.nonce)) stage = 0;
        first_replay = evidence.replay;
        anonce = evidence.nonce;
        stage = std::max(stage, 1u);
    } else if (evidence.message == 2 && client_transmitted && stage == 1 &&
               evidence.replay == first_replay) stage = 2;
    else if (evidence.message == 3 && !client_transmitted && stage == 2 &&
             first_replay != std::numeric_limits<uint64_t>::max() &&
             evidence.replay == first_replay + 1 &&
             evidence.nonce == anonce) stage = 3;
    else if (evidence.message == 4 && client_transmitted && stage == 3 &&
             evidence.replay == first_replay + 1) { stage = 4; complete = true; }
}

const char* frame_kind_label(FrameKind kind) {
    static constexpr const char* labels[] = {"Beacon", "Probe", "Deauth / disassoc", "EAPOL / PMKID",
        "Remote ID", "Pineapple", "SAE", "Data", "Association", "Authentication", "Action", "Control", "Other"};
    const auto index = static_cast<unsigned>(kind);
    return index < static_cast<unsigned>(FrameKind::Count) ? labels[index] : "Other";
}
uint32_t frame_kind_bit(FrameKind kind) { return 1u << static_cast<unsigned>(kind); }
const char* station_evidence_label(StationEvidence evidence) {
    switch (evidence) {
        case StationEvidence::Downlink: return "Downlink";
        case StationEvidence::Probe: return "Probe request";
        case StationEvidence::Authentication: return "Authentication";
        case StationEvidence::Association: return "Association request";
        case StationEvidence::Data: return "Client data";
    }
    return "Observed";
}
bool merge_station(std::vector<StationRecord>& records, const StationObservation& observation,
                   uint32_t now, std::size_t limit, std::size_t protected_index) {
    if (observation.mac.empty()) return false;
    auto found = std::find_if(records.begin(), records.end(), [&](const auto& item) {
        return item.mac == observation.mac;
    });
    if (found == records.end()) {
        if (!limit) return false;
        if (records.size() < limit) {
            records.emplace_back();
            found = std::prev(records.end());
        } else {
            std::size_t oldest_index = records.size();
            uint32_t oldest_age = 60000;
            for (std::size_t i = 0; i < records.size(); ++i) {
                const auto age = now - records[i].last_seen;
                if (i != protected_index && age > oldest_age) {
                    oldest_age = age;
                    oldest_index = i;
                }
            }
            if (oldest_index == records.size()) return false;
            records[oldest_index] = {};
            found = records.begin() + static_cast<std::ptrdiff_t>(oldest_index);
        }
        found->mac = observation.mac;
    }
    if (found->frames != std::numeric_limits<uint32_t>::max()) ++found->frames;
    found->last_seen = now;
    if (!observation.bssid.empty()) found->bssid = observation.bssid;
    if (observation.frequency_mhz && (observation.transmitted || !found->frequency_mhz))
        found->frequency_mhz = observation.frequency_mhz;
    if (observation.transmitted && observation.has_rssi) {
        found->rssi = observation.rssi;
        found->has_rssi = true;
    }
    if (static_cast<unsigned>(observation.evidence) > static_cast<unsigned>(found->evidence))
        found->evidence = observation.evidence;
    return true;
}
bool monitor_header(const uint8_t* bytes, std::size_t size, std::size_t& header,
                    int& frequency, int& rssi, bool& has_rssi) {
    return radiotap(bytes, size, header, frequency, rssi, has_rssi);
}

bool parse_frame_summary(const uint8_t* bytes, std::size_t size, FrameSummary& out) {
    out = {};
    std::size_t header{};
    if (!radiotap(bytes, size, header, out.frequency_mhz, out.rssi, out.has_rssi) || size - header < 10)
        return false;
    const auto* frame = bytes + header;
    const auto length = size - header;
    const unsigned control = le16(frame);
    if ((control & 3) != 0) return false;
    const unsigned type = (control >> 2) & 3;
    const unsigned subtype = (control >> 4) & 15;
    if (type == 0 || type == 2) {
        if (length < 24 || (type == 2 && (control & 0x0300) == 0x0300 && length < 30)) return false;
        out.receiver = address(frame + 4);
        out.sender = address(frame + 10);
        if (type == 2) {
            out.type = subtype == 4 || subtype == 12 ? "Null" : subtype >= 8 ? "QoS data" : "Data";
            out.kind = FrameKind::Data;
            EapolEvidence evidence;
            if (eapol_key(frame, length, control, evidence)) {
                out.type = evidence.pmkid ? "PMKID" : evidence.message ?
                    "EAPOL M" + std::to_string(evidence.message) : "EAPOL";
                out.kind = FrameKind::Eapol;
            }
        } else {
            static constexpr const char* names[] = {"Assoc req", "Assoc resp", "Reassoc req", "Reassoc resp",
                "Probe req", "Probe resp", "Timing", "Reserved", "Beacon", "ATIM", "Disassoc",
                "Auth", "Deauth", "Action", "Action", "Reserved"};
            out.type = names[subtype];
            out.kind = subtype == 8 ? FrameKind::Beacon :
                (subtype == 4 || subtype == 5) ? FrameKind::Probe :
                (subtype == 10 || subtype == 12) ? FrameKind::Deauth :
                (subtype <= 3) ? FrameKind::Association :
                (subtype == 13 || subtype == 14) ? FrameKind::Action :
                subtype == 11 ? FrameKind::Authentication : FrameKind::Other;
            if (subtype == 11 && length >= 26 && le16(frame + 24) == 3) {
                out.type = "SAE auth";
                out.kind = FrameKind::Sae;
            }
        }
    } else if (type == 1) {
        out.receiver = address(frame + 4);
        if (length >= 16 && subtype != 12 && subtype != 13) out.sender = address(frame + 10);
        out.type = subtype == 13 ? "ACK" : subtype == 12 ? "CTS" : subtype == 11 ? "RTS" : "Control";
        out.kind = FrameKind::Control;
    } else return false;
    if (type == 0 && (subtype == 8 || subtype == 13)) {
        platform::remote_id::Packet remote;
        if (platform::remote_id::decode_monitor_frame(bytes, size, remote)) {
            out.type = "Remote ID";
            out.kind = FrameKind::RemoteId;
        }
    }
    if (type == 0 && subtype == 8 && out.kind == FrameKind::Beacon) {
        PineappleObservation candidate;
        if (detect_pineapple_beacon(bytes, size, candidate)) {
            out.type = "Pineapple";
            out.kind = FrameKind::Pineapple;
        }
    }
    return true;
}

bool frame_matches_target(const FrameSummary& frame, std::string_view mac, int frequency_mhz) {
    return !mac.empty() && (frame.sender == mac || frame.receiver == mac) &&
           (!frequency_mhz || !frame.frequency_mhz || frame.frequency_mhz == frequency_mhz);
}

bool parse_probe_request(const uint8_t* bytes, std::size_t size, ProbeRequestObservation& out) {
    out = {};
    std::size_t header{};
    if (!radiotap(bytes, size, header, out.frequency_mhz, out.rssi, out.has_rssi) ||
        header + 24 > size) return false;
    const auto* frame = bytes + header;
    const auto length = size - header;
    const auto control = le16(frame);
    if ((control & 3) != 0 || ((control >> 2) & 3) != 0 ||
        ((control >> 4) & 15) != 4 || !individual(frame + 10))
        return false;
    out.station = address(frame + 10);
    bool found_ssid = false;
    for (std::size_t pos = 24; pos + 2 <= length;) {
        const auto tag = frame[pos];
        const auto count = static_cast<std::size_t>(frame[pos + 1]);
        pos += 2;
        if (pos + count > length) return false;
        if (tag == 0) {
            if (count > 32) return false;
            found_ssid = true;
            out.wildcard = count == 0;
            out.raw_ssid.assign(reinterpret_cast<const char*>(frame + pos), count);
            out.ssid = out.wildcard ? "<hidden>" : "";
            for (std::size_t i = 0; i < count; ++i) {
                const auto c = frame[pos + i];
                out.ssid += c >= 32 && c < 127 ? static_cast<char>(c) : '?';
            }
            break;
        }
        pos += count;
    }
    return found_ssid;
}

bool merge_probe_request(std::vector<ProbeRequestRecord>& records,
                         const ProbeRequestObservation& observation,
                         std::size_t limit) {
    auto found = std::find_if(records.begin(), records.end(), [&](const auto& record) {
        return record.wildcard == observation.wildcard && record.raw_ssid == observation.raw_ssid;
    });
    if (found == records.end()) {
        if (!limit || records.size() >= limit) return false;
        records.push_back({observation.ssid, observation.raw_ssid, observation.station, 1,
                           observation.frequency_mhz, observation.rssi,
                           observation.has_rssi, observation.wildcard});
        return true;
    }
    if (found->requests != std::numeric_limits<uint32_t>::max()) ++found->requests;
    found->last_station = observation.station;
    found->frequency_mhz = observation.frequency_mhz;
    if (observation.has_rssi) { found->rssi = observation.rssi; found->has_rssi = true; }
    return true;
}

bool parse_monitor_frame(const uint8_t* bytes, std::size_t size, FrameObservation& out) {
    out = {};
    std::size_t header{};
    bool trailing_fcs = false;
    if (!radiotap(bytes, size, header, out.frequency_mhz, out.rssi, out.has_rssi, &trailing_fcs) ||
        header + 24 > size)
        return false;
    const auto* frame = bytes + header;
    auto length = size - header;
    if (trailing_fcs) {
        if (length < 4) return false;
        length -= 4;
    }
    const unsigned control = le16(frame);
    if ((control & 3) != 0) return false;
    const unsigned type = (control >> 2) & 3;
    const unsigned subtype = (control >> 4) & 15;
    const bool to_ds = (control & 0x0100) != 0;
    const bool from_ds = (control & 0x0200) != 0;
    const uint8_t *bssid = nullptr, *client = nullptr;
    if (type == 0 && (subtype == 8 || subtype == 5)) {
        if (length < 36) return false;
        bssid = frame + 16;
        out.beacon = true;
        out.beacon_frame = subtype == 8;
        out.beacon_interval = static_cast<uint16_t>(le16(frame + 32));
        out.capability = static_cast<uint16_t>(le16(frame + 34));
        out.security_info = interpret_security((out.capability & 0x10) != 0,
                                               frame + 36, length - 36);
        out.security = out.security_info.summary;
        unsigned ds_channel{}, ht_channel{};
        for (std::size_t pos = 36; pos + 2 <= length;) {
            const unsigned tag = frame[pos], count = frame[pos + 1];
            pos += 2;
            if (pos + count > length) break;
            if (tag == 0) {
                out.hidden_ssid = out.beacon_frame && count == 0;
            }
            if (tag == 0 && count && out.raw_ssid.empty()) {
                const auto kept = std::min(count, 32u);
                out.raw_ssid.assign(reinterpret_cast<const char*>(frame + pos), kept);
                for (unsigned n = 0; n < kept; ++n) {
                    const auto c = frame[pos + n];
                    out.ssid += c >= 32 && c < 127 ? static_cast<char>(c) : '?';
                }
            }
            if (tag == 3 && count == 1) ds_channel = frame[pos];
            if (tag == 61 && count >= 1) ht_channel = frame[pos];
            pos += count;
        }
        const unsigned primary = ds_channel ? ds_channel : ht_channel;
        if (primary == 14) out.advertised_frequency_mhz = 2484;
        else if (primary >= 1 && primary <= 13) out.advertised_frequency_mhz = 2407 + 5 * primary;
        else if (primary >= 30 && primary <= 177) out.advertised_frequency_mhz = 5000 + 5 * primary;
    } else if (type == 0 && (subtype == 0 || subtype == 2)) {
        const auto fixed = subtype == 0 ? 4u : 10u;
        if (length < 24 + fixed || (control & 0x0300) != 0 ||
            !individual(frame + 4) || !individual(frame + 10) ||
            !std::equal(frame + 4, frame + 10, frame + 16)) return false;
        bssid = frame + 16;
        client = frame + 10;
        out.client_transmitted = true;
        out.station_evidence = StationEvidence::Association;
    } else if (type == 0 && subtype == 11) {
        if (length < 30 || (control & 0x0300) != 0) return false;
        const unsigned algorithm = le16(frame + 24);
        const unsigned sequence = le16(frame + 26);
        const unsigned status = le16(frame + 28);
        // Open System authentication has no algorithm-specific variable body.
        // Other algorithms require deeper validation before they can safely
        // contribute a target to the durable station inventory.
        if (algorithm != 0 || (sequence != 1 && sequence != 2)) return false;
        for (std::size_t pos = 30; pos < length;) {
            if (pos + 2 > length) return false;
            const std::size_t element_length = frame[pos + 1];
            if (pos + 2 + element_length > length) return false;
            pos += 2 + element_length;
        }
        bssid = frame + 16;
        const auto* receiver = frame + 4;
        const auto* sender = frame + 10;
        if (!individual(bssid)) return false;
        if (std::equal(bssid, bssid + 6, sender)) {
            if (!individual(receiver)) return false;
            client = receiver;
            out.client_transmitted = false;
        } else if (std::equal(bssid, bssid + 6, receiver)) {
            if (!individual(sender)) return false;
            client = sender;
            out.client_transmitted = true;
        } else return false;
        if (out.client_transmitted ? (sequence != 1 || status != 0) : sequence != 2) return false;
        out.station_evidence = StationEvidence::Authentication;
    } else if (type == 2) {
        if (to_ds == from_ds) return false;
        bssid = to_ds ? frame + 4 : frame + 10;
        client = to_ds ? frame + 10 : frame + 4;
        out.client_transmitted = to_ds;
        out.station_evidence = to_ds ? StationEvidence::Data : StationEvidence::Downlink;
        eapol_key(frame, length, control, out.eapol);
    } else return false;
    if (!bssid || !individual(bssid)) return false;
    out.bssid = address(bssid);
    if (client && individual(client) && address(client) != out.bssid) out.client = address(client);
    return true;
}
}
