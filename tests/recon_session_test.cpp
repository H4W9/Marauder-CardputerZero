// SPDX-License-Identifier: AGPL-3.0-only
#include "recon_session.h"
#include "pcap_capture.h"
#include <array>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>
namespace fs = std::filesystem;
namespace platform::wireless {
std::string vendor_for_mac(const std::string&) { return "Test vendor"; }
}
int main() {
    const auto home = fs::temp_directory_path() / "marauder-recon-session-test";
    std::error_code ec;
    fs::remove_all(home, ec);
    fs::create_directories(home / "usb" / "Marauder" / "pcap", ec);
#if defined(_WIN32)
    _putenv_s("HOME", home.string().c_str());
#else
    setenv("HOME", home.string().c_str(), 1);
#endif
    std::vector<std::uint8_t> beacon{0, 0, 13, 0, 0x28, 0, 0, 0, 0x85, 0x09, 0, 0, 0xd0};
    beacon.resize(13 + 36, 0);
    beacon[13] = 0x80;
    const std::uint8_t ap[6]{0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
    const std::uint8_t sta[6]{0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    for (int i = 0; i < 6; ++i) {
        beacon[13 + 4 + i] = 0xff;
        beacon[13 + 10 + i] = ap[i];
        beacon[13 + 16 + i] = ap[i];
    }
    beacon[13 + 34] = 0x31;
    beacon.insert(beacon.end(), {0, 4, 'T', 'e', 's', 't', 3, 1, 6});
    auto probe = beacon;
    probe.resize(13 + 24);
    probe[13] = 0x40;
    for (int i = 0; i < 6; ++i) {
        probe[13 + 4 + i] = 0xff;
        probe[13 + 10 + i] = sta[i];
        probe[13 + 16 + i] = 0xff;
    }
    probe.insert(probe.end(), {0, 4, 'T', 'e', 's', 't'});
    auto data = beacon;
    data.resize(13 + 24);
    data[13] = 0x08; data[14] = 0x01;
    for (int i = 0; i < 6; ++i) {
        data[13 + 4 + i] = ap[i];
        data[13 + 10 + i] = sta[i];
    }
    const auto source = home / "usb" / "Marauder" / "pcap" / "sample.pcap";
    platform::pcap::Writer writer;
    assert(writer.open(source));
    assert(writer.append(beacon.data(), beacon.size(), 123000000));
    assert(writer.append(probe.data(), probe.size(), 124000000));
    assert(writer.append(data.data(), data.size(), 125000000));
    writer.close();
    platform::recon::Session session;
    std::string error;
    assert(platform::recon::read_pcap(source, session, error));
    assert(session.access_points.size() == 1 && session.access_points[0].ssid == "Test");
    assert(session.access_points[0].frames == 2 && session.access_points[0].channel == 6);
    assert(session.stations.size() == 1 && session.stations[0].mac == "22:33:44:55:66:77");
    assert(session.stations[0].bssid == "10:20:30:40:50:60" &&
           session.stations[0].evidence == platform::wireless::StationEvidence::Data);
    assert(session.probes.size() == 1 && session.probes[0].requests == 1);
    assert(session.channels.size() == 1 && session.channels[0] == 6);
    const auto files = platform::recon::list_pcap(home / "usb");
    assert(files.size() == 1 && files[0].relative_path == "Marauder/pcap/sample.pcap");
    platform::recon::Session imported;
    assert(platform::recon::import_pcap(home / "usb", files[0].relative_path, 0, imported, error));
    assert(imported.evidence_file.find("import_") == 0 && imported.source == "USB PCAP");
    const auto saved = platform::recon::list();
    assert(saved.size() == 1 && saved[0].counts[0] == 1 && saved[0].counts[1] == 1);
    platform::recon::Session loaded;
    assert(platform::recon::load(saved[0].name, loaded, error));
    assert(loaded.stations[0].bssid == session.stations[0].bssid);
    assert(loaded.probes[0].requests == 1);
    const auto raw = home / "raw.pcap";
    {
        std::ofstream out(raw, std::ios::binary);
        std::array<std::uint8_t, 24> header{};
        header[0] = 0xd4; header[1] = 0xc3; header[2] = 0xb2; header[3] = 0xa1;
        header[4] = 2; header[6] = 4; header[16] = 0xff; header[17] = 0xff; header[20] = 105;
        out.write(reinterpret_cast<const char*>(header.data()), header.size());
        std::array<std::uint8_t, 16> record{};
        record[0] = 123;
        const auto length = beacon.size() - 13;
        record[8] = record[12] = static_cast<std::uint8_t>(length);
        out.write(reinterpret_cast<const char*>(record.data()), record.size());
        out.write(reinterpret_cast<const char*>(beacon.data() + 13), length);
    }
    platform::recon::Session raw_session;
    assert(platform::recon::read_pcap(raw, raw_session, error));
    assert(raw_session.access_points.size() == 1 && raw_session.access_points[0].channel == 6);
    assert(!raw_session.access_points[0].has_rssi);
    const auto bad = home / "usb" / "bad.pcap";
    std::ofstream(bad, std::ios::binary) << "pcapng";
    assert(!platform::recon::read_pcap(bad, loaded, error));
    fs::remove_all(home, ec);
}
