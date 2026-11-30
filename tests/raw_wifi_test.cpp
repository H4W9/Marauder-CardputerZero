// SPDX-License-Identifier: AGPL-3.0-only
#include "raw_wifi.h"
#include <cassert>
#include <cstdint>
#include <vector>

using platform::wireless::FrameObservation;
using platform::wireless::parse_monitor_frame;
using platform::wireless::parse_frame_summary;
using platform::wireless::frame_matches_target;
using platform::wireless::FrameKind;
using platform::wireless::ProbeRequestObservation;
using platform::wireless::ProbeRequestRecord;
using platform::wireless::parse_probe_request;
using platform::wireless::merge_probe_request;

int main() {
    // Radiotap with channel 6 and -48 dBm, followed by a beacon.
    std::vector<uint8_t> beacon{0, 0, 13, 0, 0x28, 0, 0, 0, 0x85, 0x09, 0, 0, 0xd0};
    beacon.resize(13 + 36, 0);
    beacon[13] = 0x80;
    const uint8_t ap[6]{0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
    for (int i = 0; i < 6; ++i) {
        beacon[13 + 4 + i] = 0xff;
        beacon[13 + 10 + i] = ap[i];
        beacon[13 + 16 + i] = ap[i];
    }
    beacon[13 + 32] = 0xc8; beacon[13 + 33] = 0x00; // 200 TU beacon interval.
    beacon[13 + 34] = 0x31; beacon[13 + 35] = 0x04; // Capability flags.
    beacon.insert(beacon.end(), {0, 4, 'T', 'e', 's', 't', 3, 1, 1,
        48, 20, 1, 0, 0, 15, 172, 4, 1, 0, 0, 15, 172, 4,
        1, 0, 0, 15, 172, 2, 0, 0});
    FrameObservation observed;
    assert(parse_monitor_frame(beacon.data(), beacon.size(), observed));
    assert(observed.beacon && observed.bssid == "10:20:30:40:50:60");
    assert(observed.ssid == "Test" && observed.raw_ssid == "Test" && observed.security == "WPA2 Personal");
    assert(observed.beacon_interval == 200 && observed.capability == 0x0431);
    assert(observed.security_info.akm == "PSK" && observed.security_info.pairwise == "CCMP-128");
    assert(observed.frequency_mhz == 2437 && observed.has_rssi && observed.rssi == -48);
    assert(observed.advertised_frequency_mhz == 2412);
    auto hidden_beacon = beacon;
    hidden_beacon.erase(hidden_beacon.begin() + 51, hidden_beacon.begin() + 55);
    hidden_beacon[50] = 0;
    assert(parse_monitor_frame(hidden_beacon.data(), hidden_beacon.size(), observed));
    assert(observed.beacon_frame && observed.hidden_ssid && observed.raw_ssid.empty());
    hidden_beacon[13] = 0x50; // Probe response with an empty SSID is not hidden-beacon state.
    assert(parse_monitor_frame(hidden_beacon.data(), hidden_beacon.size(), observed));
    assert(!observed.beacon_frame && !observed.hidden_ssid);
    auto ht_beacon = beacon;
    ht_beacon[13 + 36 + 6] = 61; // HT Operation primary channel, without DS Parameters.
    ht_beacon[13 + 36 + 8] = 36;
    assert(parse_monitor_frame(ht_beacon.data(), ht_beacon.size(), observed));
    assert(observed.advertised_frequency_mhz == 5180);
    platform::wireless::FrameSummary summary;
    assert(parse_frame_summary(beacon.data(), beacon.size(), summary));
    assert(summary.type == "Beacon" && summary.sender == observed.bssid);
    assert(summary.kind == FrameKind::Beacon);
    assert(summary.receiver == "FF:FF:FF:FF:FF:FF");

    std::vector<uint8_t> uplink{0, 0, 13, 0, 0x28, 0, 0, 0, 0x85, 0x09, 0, 0, 0xc4};
    uplink.resize(13 + 24, 0);
    uplink[13] = 0x08; uplink[14] = 0x01; // Data, To DS.
    const uint8_t client[6]{0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    for (int i = 0; i < 6; ++i) { uplink[13 + 4 + i] = ap[i]; uplink[13 + 10 + i] = client[i]; }
    assert(parse_monitor_frame(uplink.data(), uplink.size(), observed));
    assert(observed.client == "22:33:44:55:66:77" && observed.client_transmitted);
    assert(observed.rssi == -60);
    assert(parse_frame_summary(uplink.data(), uplink.size(), summary));
    assert(summary.type == "Data" && summary.sender == observed.client && summary.receiver == observed.bssid);
    assert(summary.kind == FrameKind::Data);
    assert(frame_matches_target(summary, observed.client, 2437));
    assert(frame_matches_target(summary, observed.bssid, 2437));
    assert(!frame_matches_target(summary, observed.client, 2462));
    assert(!frame_matches_target(summary, "AA:BB:CC:DD:EE:FF", 2437));

    uplink[14] = 0x02; // From DS: AP transmitter, client receiver.
    for (int i = 0; i < 6; ++i) { uplink[13 + 4 + i] = client[i]; uplink[13 + 10 + i] = ap[i]; }
    assert(parse_monitor_frame(uplink.data(), uplink.size(), observed));
    assert(observed.client == "22:33:44:55:66:77" && !observed.client_transmitted);
    assert(parse_frame_summary(uplink.data(), uplink.size(), summary));
    assert(summary.sender == observed.bssid && summary.receiver == observed.client);

    auto authentication = [&](bool from_client) {
        std::vector<uint8_t> frame(uplink.begin(), uplink.begin() + 13);
        frame.resize(13 + 30, 0);
        frame[13] = 0xb0;
        for (int i = 0; i < 6; ++i) {
            frame[13 + 4 + i] = from_client ? ap[i] : client[i];
            frame[13 + 10 + i] = from_client ? client[i] : ap[i];
            frame[13 + 16 + i] = ap[i];
        }
        frame[13 + 26] = from_client ? 1 : 2;
        return frame;
    };
    for (const bool from_client : {true, false}) {
        auto auth = authentication(from_client);
        assert(parse_monitor_frame(auth.data(), auth.size(), observed));
        assert(observed.bssid == "10:20:30:40:50:60");
        assert(observed.client == "22:33:44:55:66:77");
        assert(observed.client_transmitted == from_client);
    }
    auto failed_auth = authentication(false);
    failed_auth[13 + 28] = 13;
    assert(parse_monitor_frame(failed_auth.data(), failed_auth.size(), observed));
    auto client_failure = authentication(true);
    client_failure[13 + 28] = 13;
    assert(!parse_monitor_frame(client_failure.data(), client_failure.size(), observed));
    auto reversed_client_sequence = authentication(true);
    reversed_client_sequence[13 + 26] = 2;
    assert(!parse_monitor_frame(reversed_client_sequence.data(), reversed_client_sequence.size(), observed));
    auto reversed_ap_sequence = authentication(false);
    reversed_ap_sequence[13 + 26] = 1;
    assert(!parse_monitor_frame(reversed_ap_sequence.data(), reversed_ap_sequence.size(), observed));
    auto short_auth = authentication(true);
    short_auth.pop_back();
    assert(!parse_monitor_frame(short_auth.data(), short_auth.size(), observed));
    auto foreign_auth = authentication(true);
    foreign_auth[13 + 16] = 0x42;
    assert(!parse_monitor_frame(foreign_auth.data(), foreign_auth.size(), observed));
    auto broadcast_auth = authentication(true);
    for (int i = 0; i < 6; ++i) broadcast_auth[13 + 4 + i] = 0xff;
    assert(!parse_monitor_frame(broadcast_auth.data(), broadcast_auth.size(), observed));
    auto invalid_version = authentication(true);
    invalid_version[13] |= 1;
    assert(!parse_monitor_frame(invalid_version.data(), invalid_version.size(), observed));
    auto invalid_ds = authentication(true);
    invalid_ds[14] |= 1;
    assert(!parse_monitor_frame(invalid_ds.data(), invalid_ds.size(), observed));
    for (uint8_t algorithm = 1; algorithm <= 7; ++algorithm) {
        auto invalid_algorithm = authentication(true);
        invalid_algorithm[13 + 24] = algorithm;
        assert(!parse_monitor_frame(invalid_algorithm.data(), invalid_algorithm.size(), observed));
    }
    for (const uint8_t sequence : {0, 3, 4}) {
        auto invalid_sequence = authentication(true);
        invalid_sequence[13 + 26] = sequence;
        assert(!parse_monitor_frame(invalid_sequence.data(), invalid_sequence.size(), observed));
    }
    auto optional_auth_ie = authentication(true);
    optional_auth_ie.insert(optional_auth_ie.end(), {221, 6, 1, 2, 3, 4, 5, 6});
    assert(parse_monitor_frame(optional_auth_ie.data(), optional_auth_ie.size(), observed));
    auto truncated_auth_ie = optional_auth_ie;
    truncated_auth_ie.pop_back();
    assert(!parse_monitor_frame(truncated_auth_ie.data(), truncated_auth_ie.size(), observed));
    auto orphan_auth_byte = authentication(true);
    orphan_auth_byte.push_back(0);
    assert(!parse_monitor_frame(orphan_auth_byte.data(), orphan_auth_byte.size(), observed));
    auto fcs_auth = authentication(true);
    fcs_auth.erase(fcs_auth.begin(), fcs_auth.begin() + 13);
    fcs_auth.insert(fcs_auth.begin(), {0, 0, 15, 0, 0x2a, 0, 0, 0,
                                      0x10, 0, 0x85, 0x09, 0, 0, 0xc4});
    fcs_auth.insert(fcs_auth.end(), {0xde, 0xad, 0xbe, 0xef});
    assert(parse_monitor_frame(fcs_auth.data(), fcs_auth.size(), observed));
    auto association = authentication(true);
    association[13] = 0x00;
    assert(parse_monitor_frame(association.data(), association.size(), observed));
    assert(observed.client == "22:33:44:55:66:77" &&
           observed.station_evidence == platform::wireless::StationEvidence::Association);
    association.resize(13 + 27);
    assert(!parse_monitor_frame(association.data(), association.size(), observed));

    uplink[13] = 0xD4; uplink[14] = 0; uplink.resize(13 + 10);
    assert(parse_frame_summary(uplink.data(), uplink.size(), summary));
    assert(summary.type == "ACK" && summary.sender.empty() && summary.receiver == "22:33:44:55:66:77");
    assert(summary.kind == FrameKind::Control);
    auto sae = beacon;
    sae[2] = 13;
    sae[13] = 0xB0; // Authentication subtype, SAE algorithm 3.
    sae[13 + 24] = 3;
    sae[13 + 25] = 0;
    assert(parse_frame_summary(sae.data(), sae.size(), summary));
    assert(summary.type == "SAE auth" && summary.kind == FrameKind::Sae);
    auto eapol = uplink;
    eapol[13] = 0x08;
    eapol[14] = 0x01;
    eapol.resize(13 + 24);
    eapol.insert(eapol.end(), {0xAA, 0xAA, 0x03, 0, 0, 0, 0x88, 0x8E});
    eapol.resize(13 + 24 + 8 + 99 + 22, 0);
    const auto key = 13 + 24 + 8;
    eapol[key + 1] = 3; // EAPOL-Key.
    eapol[key + 3] = 117; // Descriptor body plus 22 bytes of key data.
    eapol[key + 4] = 2; // RSN key descriptor.
    eapol[key + 6] = 0x08; // Pairwise key.
    eapol[key + 98] = 22; // Key data length.
    eapol[key + 99] = 221; eapol[key + 100] = 20;
    eapol[key + 102] = 0x0F; eapol[key + 103] = 0xAC; eapol[key + 104] = 4;
    assert(parse_frame_summary(eapol.data(), eapol.size(), summary));
    assert(summary.type == "PMKID" && summary.kind == FrameKind::Eapol);
    eapol[key + 104] = 0;
    assert(parse_frame_summary(eapol.data(), eapol.size(), summary));
    assert(summary.type == "EAPOL" && summary.kind == FrameKind::Eapol);
    eapol[14] |= 0x40; // Protected data must not be inspected as clear EAPOL.
    assert(parse_frame_summary(eapol.data(), eapol.size(), summary));
    assert(summary.kind == FrameKind::Data);
    auto key_frame = [&](unsigned info, bool from_ap, unsigned replay) {
        auto frame = eapol;
        frame.resize(13 + 24 + 8 + 99);
        frame[13] = 0x08;
        frame[14] = from_ap ? 0x02 : 0x01;
        for (int i = 0; i < 6; ++i) {
            frame[13 + 4 + i] = from_ap ? client[i] : ap[i];
            frame[13 + 10 + i] = from_ap ? ap[i] : client[i];
            frame[13 + 16 + i] = from_ap ? ap[i] : client[i];
        }
        frame[key + 3] = 95;
        frame[key + 5] = static_cast<uint8_t>(info >> 8);
        frame[key + 6] = static_cast<uint8_t>(info);
        frame[key + 16] = static_cast<uint8_t>(replay);
        frame[key + 98] = 0;
        for (int i = 0; i < 32; ++i) frame[key + 17 + i] = static_cast<uint8_t>(i + 1);
        return frame;
    };
    platform::wireless::HandshakeState handshake;
    for (const auto message : {1u, 2u, 3u, 4u}) {
        const auto frame = key_frame(message == 1 ? 0x0088 : message == 2 ? 0x0108 :
                                     message == 3 ? 0x03C8 : 0x0308,
                                     message == 1 || message == 3, message <= 2 ? 5 : 6);
        assert(parse_monitor_frame(frame.data(), frame.size(), observed));
        assert(observed.client == "22:33:44:55:66:77" && observed.eapol.message == message);
        assert(parse_frame_summary(frame.data(), frame.size(), summary));
        assert(summary.type == "EAPOL M" + std::to_string(message));
        handshake.observe(observed.eapol, observed.client_transmitted);
        assert(handshake.stage == message);
        assert(handshake.complete == (message == 4));
    }
    platform::wireless::HandshakeState mismatched;
    for (const auto message : {1u, 2u, 3u}) {
        const auto frame = key_frame(message == 1 ? 0x0088 : message == 2 ? 0x0108 : 0x03C8,
                                     message == 1 || message == 3, message <= 2 ? 5 : 6);
        assert(parse_monitor_frame(frame.data(), frame.size(), observed));
        mismatched.observe(observed.eapol, observed.client_transmitted);
    }
    const auto wrong_fourth = key_frame(0x0308, false, 7);
    assert(parse_monitor_frame(wrong_fourth.data(), wrong_fourth.size(), observed));
    mismatched.observe(observed.eapol, observed.client_transmitted);
    assert(!mismatched.complete && mismatched.stage == 3);
    auto pmkid_frame = key_frame(0x0088, true, 9);
    pmkid_frame.resize(13 + 24 + 8 + 99 + 22, 0);
    pmkid_frame[key + 3] = 117;
    pmkid_frame[key + 98] = 22;
    pmkid_frame[key + 99] = 221;
    pmkid_frame[key + 100] = 20;
    pmkid_frame[key + 102] = 0x0F;
    pmkid_frame[key + 103] = 0xAC;
    pmkid_frame[key + 104] = 4;
    assert(parse_monitor_frame(pmkid_frame.data(), pmkid_frame.size(), observed));
    assert(observed.eapol.message == 1 && observed.eapol.pmkid);
    platform::wireless::HandshakeState pmkid_state;
    pmkid_state.observe(observed.eapol, observed.client_transmitted);
    assert(pmkid_state.pmkid_seen && !pmkid_state.complete);
    std::vector<uint8_t> probe{0, 0, 13, 0, 0x28, 0, 0, 0, 0x85, 0x09, 0, 0, 0xb8};
    probe.resize(13 + 24, 0);
    probe[13] = 0x40; // Probe request.
    for (int i = 0; i < 6; ++i) {
        probe[13 + 4 + i] = 0xff;
        probe[13 + 10 + i] = client[i];
        probe[13 + 16 + i] = 0xff;
    }
    probe.insert(probe.end(), {0, 4, 'H', 'o', 'm', 'e', 1, 1, 0x82});
    ProbeRequestObservation requested;
    assert(parse_probe_request(probe.data(), probe.size(), requested));
    assert(requested.ssid == "Home" && requested.raw_ssid == "Home" && !requested.wildcard);
    assert(requested.station == "22:33:44:55:66:77");
    assert(requested.frequency_mhz == 2437 && requested.has_rssi && requested.rssi == -72);
    std::vector<ProbeRequestRecord> requests;
    assert(merge_probe_request(requests, requested, 2));
    assert(merge_probe_request(requests, requested, 2));
    assert(requests.size() == 1 && requests[0].requests == 2 && requests[0].raw_ssid == "Home");
    auto wildcard_probe = probe;
    wildcard_probe.erase(wildcard_probe.begin() + 39, wildcard_probe.begin() + 43);
    wildcard_probe[38] = 0;
    assert(parse_probe_request(wildcard_probe.data(), wildcard_probe.size(), requested));
    assert(requested.wildcard && requested.ssid == "<hidden>" && requested.raw_ssid.empty());
    assert(merge_probe_request(requests, requested, 2) && requests.size() == 2);
    auto third = requested; third.wildcard = false; third.raw_ssid = "Other"; third.ssid = "Other";
    assert(!merge_probe_request(requests, third, 2) && requests.size() == 2);
    auto malformed_probe = probe;
    malformed_probe[38] = 33;
    assert(!parse_probe_request(malformed_probe.data(), malformed_probe.size(), requested));
    auto future_version_probe = probe;
    future_version_probe[13] |= 1;
    assert(!parse_probe_request(future_version_probe.data(), future_version_probe.size(), requested));
    assert(!parse_probe_request(beacon.data(), beacon.size(), requested));

    using platform::wireless::StationEvidence;
    using platform::wireless::StationObservation;
    using platform::wireless::StationRecord;
    std::vector<StationRecord> stations;
    const StationObservation probe_station{"22:33:44:55:66:77", "", 2437, -72, true, true,
                                            StationEvidence::Probe};
    assert(platform::wireless::merge_station(stations, probe_station, 100, 2));
    assert(stations.size() == 1 && stations[0].bssid.empty() && stations[0].has_rssi);
    auto client_association = authentication(true);
    client_association.resize(13 + 28);
    client_association[13] = 0x00; // Association request from a client, before any data exchange.
    assert(parse_monitor_frame(client_association.data(), client_association.size(), observed));
    assert(observed.client == probe_station.mac && observed.station_evidence == StationEvidence::Association);
    assert(platform::wireless::merge_station(stations,
        {observed.client, observed.bssid, observed.frequency_mhz, observed.rssi,
         observed.has_rssi, observed.client_transmitted, observed.station_evidence}, 200, 2));
    assert(stations.size() == 1 && stations[0].bssid == observed.bssid &&
           stations[0].evidence == StationEvidence::Association && stations[0].frames == 2);
    auto malformed_association = client_association;
    malformed_association[13 + 4] ^= 0x20;
    assert(!parse_monitor_frame(malformed_association.data(), malformed_association.size(), observed));
    auto reassociation = client_association;
    reassociation.resize(13 + 34);
    reassociation[13] = 0x20;
    assert(parse_monitor_frame(reassociation.data(), reassociation.size(), observed));
    stations[0].last_seen = 100;
    const StationObservation other_station{"12:34:56:78:9A:BC", "", 2462, -60, true, true,
                                           StationEvidence::Probe};
    assert(platform::wireless::merge_station(stations, other_station, 200, 2));
    const StationObservation new_station{"12:34:56:78:9A:BD", "", 2462, -55, true, true,
                                         StationEvidence::Probe};
    assert(platform::wireless::merge_station(stations, new_station, 70000, 2, 0));
    assert(stations[0].mac == probe_station.mac && stations[1].mac == new_station.mac);

    assert(!parse_monitor_frame(beacon.data(), 7, observed));
    beacon[2] = 0xff;
    assert(!parse_monitor_frame(beacon.data(), beacon.size(), observed));
}
