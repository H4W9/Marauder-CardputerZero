// SPDX-License-Identifier: AGPL-3.0-only
#include "channel_activity.h"
#include "pwnagotchi_wifi.h"
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

int main() {
    using namespace platform::wireless;
    ChannelActivityStore activity;
    activity.reset({2412, 2437});
    activity.tuned(2412, 100);
    activity.observe(2412, FrameKind::Beacon);
    activity.observe(2412, FrameKind::Data);
    activity.observe(2462, FrameKind::Data); // Unsupported channel is ignored.
    activity.tuned(2437, 600);
    activity.observe(2437, FrameKind::Probe);
    const auto rows = activity.snapshot(1100);
    assert(rows.size() == 2 && rows[0].frames == 2 && rows[0].beacons == 1);
    assert(rows[0].data == 1 && rows[0].last_rate == 4);
    assert(rows[1].frames == 1 && rows[1].probes == 1 && rows[1].last_rate == 2);

    std::vector<uint8_t> beacon{0, 0, 13, 0, 0x28, 0, 0, 0, 0x85, 0x09, 0, 0, 0xd0};
    beacon.resize(13 + 36, 0);
    beacon[13] = 0x80;
    const uint8_t mac[]{0xde, 0xad, 0xbe, 0xef, 0xde, 0xad};
    for (int i = 0; i < 6; ++i) {
        beacon[13 + 4 + i] = 0xff;
        beacon[13 + 10 + i] = mac[i];
        beacon[13 + 16 + i] = mac[i];
    }
    const std::string json = R"({"name":"pwny","version":"1.5","pwnd_tot":42,"uptime":100,"policy":{"deauth":true}})";
    beacon.push_back(221);
    beacon.push_back(static_cast<uint8_t>(json.size()));
    beacon.insert(beacon.end(), json.begin(), json.end());
    PwnagotchiObservation found;
    assert(parse_pwnagotchi_beacon(beacon.data(), beacon.size(), found));
    assert(found.name == "pwny" && found.pwnd_total == 42 && found.uptime_seconds == 100);
    assert(found.deauth && found.frequency_mhz == 2437 && found.rssi == -48);
    beacon[13 + 10] = 0x10;
    assert(!parse_pwnagotchi_beacon(beacon.data(), beacon.size(), found));
    beacon[13 + 10] = 0xde;
    beacon.resize(13 + 36);
    assert(!parse_pwnagotchi_beacon(beacon.data(), beacon.size(), found));
}
