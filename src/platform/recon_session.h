// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "raw_wifi.h"
#include "wireless_scan.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace platform::recon {
struct BluetoothDevice {
    std::string address, name, address_type, type, vendor;
    int rssi{-128};
    std::uint64_t sightings{};
};

struct Session {
    std::int64_t created{};
    std::string source, adapter, evidence_file;
    std::vector<int> channels;
    std::vector<wireless::WifiNetwork> access_points;
    std::vector<wireless::StationRecord> stations;
    std::vector<wireless::ProbeRequestRecord> probes;
    std::vector<BluetoothDevice> bluetooth;
};

struct File {
    std::string name;
    std::int64_t created{};
    std::string source, adapter, evidence_file;
    std::vector<int> channels;
    std::array<std::size_t, 4> counts{};
};

struct ExternalFile {
    std::string relative_path;
    std::uintmax_t bytes{};
};

struct ImportProgress {
    std::atomic<bool> cancel{false};
    std::atomic<int> phase{0}; // 1 copying, 2 parsing
    std::atomic<std::uint64_t> done{0}, total{0};
};

std::filesystem::path directory();
bool save(const Session& session, std::string& name, std::string& error);
std::vector<File> list();
bool load(const std::string& name, Session& session, std::string& error);
std::vector<ExternalFile> list_pcap(const std::filesystem::path& mount);
bool import_pcap(const std::filesystem::path& mount, const std::string& relative_path,
                 unsigned reserve_mib, Session& session, std::string& error,
                 ImportProgress* progress = nullptr);
bool read_pcap(const std::filesystem::path& path, Session& session, std::string& error,
               ImportProgress* progress = nullptr);
} // namespace platform::recon
