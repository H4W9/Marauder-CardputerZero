// SPDX-License-Identifier: AGPL-3.0-only
#include "recon_session.h"
#include "pcap_capture.h"
#include "channel_survey.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <set>
#include <unordered_map>

namespace platform::recon {
namespace {
namespace fs = std::filesystem;
constexpr std::size_t max_aps = 2048, max_stations = 2048, max_probes = 1024, max_ble = 2048;
constexpr std::uintmax_t max_session_bytes = 8 * 1024 * 1024;
constexpr std::uintmax_t max_import_bytes = 4ULL * 1024 * 1024 * 1024;
std::string clean(std::string text) {
    if (text.size() > 256) text.resize(256);
    for (auto& c : text) if (c == '\r' || c == '\n' || c == '\0') c = ' ';
    return text;
}
bool valid_name(const std::string& name) {
    return !name.empty() && name.size() <= 96 && fs::path(name).filename() == name &&
           fs::path(name).extension() == ".recon";
}
bool safe_regular(const fs::path& path) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(path, ec)) && !ec;
}
bool read_header(std::istream& in, Session& result, std::array<std::size_t, 5>& counts) {
    std::string magic;
    if (!(in >> magic) || magic != "MARAUDER_RECON_1") return false;
    if (!(in >> result.created >> std::quoted(result.source) >> std::quoted(result.adapter) >>
          std::quoted(result.evidence_file) >> counts[0] >> counts[1] >> counts[2] >>
          counts[3] >> counts[4])) return false;
    if (counts[0] > max_aps || counts[1] > max_stations || counts[2] > max_probes ||
        counts[3] > max_ble || counts[4] > 256) return false;
    result.channels.resize(counts[4]);
    for (auto& channel : result.channels)
        if (!(in >> channel) || channel < 1 || channel > 233) return false;
    return true;
}
bool read32(std::istream& in, bool big, std::uint32_t& value) {
    std::array<unsigned char, 4> b{};
    if (!in.read(reinterpret_cast<char*>(b.data()), b.size())) return false;
    value = big ? (std::uint32_t(b[0]) << 24) | (std::uint32_t(b[1]) << 16) |
                  (std::uint32_t(b[2]) << 8) | b[3] :
                  std::uint32_t(b[0]) | (std::uint32_t(b[1]) << 8) |
                  (std::uint32_t(b[2]) << 16) | (std::uint32_t(b[3]) << 24);
    return true;
}
void collect(Session& result, const std::uint8_t* bytes, std::size_t size,
             std::unordered_map<std::string, std::size_t>& aps,
             std::unordered_map<std::string, std::size_t>& stations,
             std::unordered_map<std::string, std::size_t>& probes, std::set<int>& channels) {
    wireless::ProbeRequestObservation probe;
    if (wireless::parse_probe_request(bytes, size, probe)) {
        const auto key = std::string(probe.wildcard ? "1" : "0") + probe.raw_ssid;
        if (!probes.count(key) && result.probes.size() < max_probes) {
            probes[key] = result.probes.size();
            result.probes.push_back({probe.ssid, probe.raw_ssid, probe.station, 0,
                                     probe.frequency_mhz, probe.rssi, probe.has_rssi, probe.wildcard});
        }
        if (probes.count(key)) {
            auto& record = result.probes[probes[key]];
            ++record.requests;
            record.last_station = probe.station;
            record.frequency_mhz = probe.frequency_mhz;
            if (probe.has_rssi) { record.rssi = probe.rssi; record.has_rssi = true; }
        }
        if (probe.frequency_mhz) channels.insert(wireless::channel_number(probe.frequency_mhz));
        if (!probe.station.empty() && !stations.count(probe.station) &&
            result.stations.size() < max_stations) {
            stations[probe.station] = result.stations.size();
            result.stations.push_back({});
            result.stations.back().mac = probe.station;
        }
        if (stations.count(probe.station)) {
            auto& station = result.stations[stations[probe.station]];
            ++station.frames;
            if (probe.frequency_mhz) station.frequency_mhz = probe.frequency_mhz;
            if (probe.has_rssi) { station.rssi = probe.rssi; station.has_rssi = true; }
            station.evidence = std::max(station.evidence, wireless::StationEvidence::Probe);
        }
    }
    wireless::FrameObservation frame;
    if (!wireless::parse_monitor_frame(bytes, size, frame)) return;
    const int frequency = frame.advertised_frequency_mhz ? frame.advertised_frequency_mhz : frame.frequency_mhz;
    if (frequency) channels.insert(wireless::channel_number(frequency));
    if (!frame.client.empty() && !stations.count(frame.client) && result.stations.size() < max_stations) {
        stations[frame.client] = result.stations.size();
        result.stations.push_back({});
        result.stations.back().mac = frame.client;
    }
    if (!frame.client.empty() && stations.count(frame.client)) {
        auto& station = result.stations[stations[frame.client]];
        ++station.frames;
        station.bssid = frame.bssid;
        if (frame.frequency_mhz && (frame.client_transmitted || !station.frequency_mhz))
            station.frequency_mhz = frame.frequency_mhz;
        if (frame.client_transmitted && frame.has_rssi) {
            station.rssi = frame.rssi; station.has_rssi = true;
        }
        station.evidence = std::max(station.evidence, frame.station_evidence);
    }
    if (!aps.count(frame.bssid)) {
        if (result.access_points.size() >= max_aps) return;
        aps[frame.bssid] = result.access_points.size();
        result.access_points.push_back({});
        result.access_points.back().bssid = frame.bssid;
        result.access_points.back().ssid = "[hidden/unknown]";
    }
    auto& ap = result.access_points[aps[frame.bssid]];
    ++ap.frames;
    if (frame.beacon) {
        if (!frame.ssid.empty()) ap.ssid = frame.ssid;
        ap.security = frame.security;
        ap.security_info = frame.security_info;
        if (frame.has_rssi) { ap.rssi = frame.rssi; ap.has_rssi = true; }
    }
    if (frame.advertised_frequency_mhz || !ap.frequency_mhz) ap.frequency_mhz = frequency;
    ap.channel = wireless::channel_number(ap.frequency_mhz);
}
} // namespace

fs::path directory() {
    const char* home = std::getenv("HOME");
    return (home && *home ? fs::path(home) : fs::temp_directory_path()) /
           "Documents" / "Marauder" / "recon";
}
bool save(const Session& session, std::string& name, std::string& error) {
    if (session.access_points.empty() && session.stations.empty() &&
        session.probes.empty() && session.bluetooth.empty()) {
        error = "No devices to save"; return false;
    }
    std::error_code ec;
    const auto root = directory();
    fs::create_directories(root, ec);
    if (ec) { error = "Cannot create session folder"; return false; }
    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    name = "recon_" + std::to_string(stamp) + ".recon";
    const auto target = root / name, temporary = root / (name + ".tmp");
    if (fs::exists(target, ec) || ec) { error = "Session name already exists"; return false; }
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    if (!out) { error = "Cannot write session"; return false; }
    out << "MARAUDER_RECON_1\n" << session.created << ' '
        << std::quoted(clean(session.source)) << ' ' << std::quoted(clean(session.adapter)) << ' '
        << std::quoted(clean(session.evidence_file)) << ' ' << session.access_points.size() << ' '
        << session.stations.size() << ' ' << session.probes.size() << ' '
        << session.bluetooth.size() << ' ' << session.channels.size() << '\n';
    for (auto channel : session.channels) out << channel << ' ';
    out << '\n';
    for (const auto& ap : session.access_points)
        out << std::quoted(clean(ap.bssid)) << ' ' << std::quoted(clean(ap.ssid)) << ' '
            << std::quoted(clean(ap.vendor)) << ' ' << std::quoted(clean(ap.security)) << ' '
            << ap.frequency_mhz << ' ' << ap.rssi << ' ' << ap.has_rssi << ' ' << ap.frames << '\n';
    for (const auto& sta : session.stations)
        out << std::quoted(clean(sta.mac)) << ' ' << std::quoted(clean(sta.vendor)) << ' '
            << std::quoted(clean(sta.bssid)) << ' ' << sta.frequency_mhz << ' '
            << sta.rssi << ' ' << sta.has_rssi << ' ' << unsigned(sta.evidence) << ' '
            << sta.frames << '\n';
    for (const auto& probe : session.probes)
        out << std::quoted(clean(probe.ssid)) << ' ' << std::quoted(clean(probe.last_station)) << ' '
            << probe.frequency_mhz << ' ' << probe.rssi << ' ' << probe.has_rssi << ' '
            << probe.requests << '\n';
    for (const auto& ble : session.bluetooth)
        out << std::quoted(clean(ble.address)) << ' ' << std::quoted(clean(ble.name)) << ' '
            << std::quoted(clean(ble.address_type)) << ' ' << std::quoted(clean(ble.type)) << ' '
            << std::quoted(clean(ble.vendor)) << ' ' << ble.rssi << ' ' << ble.sightings << '\n';
    out.flush();
    if (!out.good()) { out.close(); fs::remove(temporary, ec); error = "Session write failed"; return false; }
    out.close();
    if (fs::file_size(temporary, ec) > max_session_bytes || ec) {
        fs::remove(temporary, ec); error = "Session inventory exceeds storage limit"; return false;
    }
    fs::rename(temporary, target, ec);
    if (ec) { fs::remove(temporary, ec); error = "Cannot finish session save"; return false; }
    return true;
}
std::vector<File> list() {
    std::vector<File> files;
    std::error_code ec;
    const auto root = directory();
    if (!fs::exists(root, ec)) return files;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end && files.size() < 256; it.increment(ec)) {
        if (!safe_regular(it->path()) || !valid_name(it->path().filename().string()) ||
            it->file_size(ec) > max_session_bytes || ec) { ec.clear(); continue; }
        std::ifstream in(it->path(), std::ios::binary);
        File file;
        file.name = it->path().filename().string();
        Session summary;
        std::array<std::size_t, 5> counts{};
        if (!read_header(in, summary, counts)) continue;
        file.created = summary.created;
        file.source = std::move(summary.source);
        file.adapter = std::move(summary.adapter);
        file.evidence_file = std::move(summary.evidence_file);
        file.channels = std::move(summary.channels);
        std::copy_n(counts.begin(), 4, file.counts.begin());
        files.push_back(std::move(file));
    }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.name > b.name; });
    return files;
}
bool load(const std::string& name, Session& session, std::string& error) {
    std::error_code ec;
    const auto path = directory() / name;
    if (!valid_name(name) || !safe_regular(path) || fs::file_size(path, ec) > max_session_bytes || ec) {
        error = "Invalid session file"; return false;
    }
    std::ifstream in(path, std::ios::binary);
    Session loaded;
    std::array<std::size_t, 5> counts{};
    if (!read_header(in, loaded, counts)) { error = "Unsupported session file"; return false; }
    loaded.access_points.resize(counts[0]);
    loaded.stations.resize(counts[1]);
    loaded.probes.resize(counts[2]);
    loaded.bluetooth.resize(counts[3]);
    for (auto& ap : loaded.access_points) {
        if (!(in >> std::quoted(ap.bssid) >> std::quoted(ap.ssid) >>
              std::quoted(ap.vendor) >> std::quoted(ap.security) >> ap.frequency_mhz >>
              ap.rssi >> ap.has_rssi >> ap.frames)) { error = "Damaged AP records"; return false; }
        ap.channel = wireless::channel_number(ap.frequency_mhz);
    }
    for (auto& sta : loaded.stations) {
        unsigned evidence{};
        if (!(in >> std::quoted(sta.mac) >> std::quoted(sta.vendor) >>
              std::quoted(sta.bssid) >> sta.frequency_mhz >> sta.rssi >>
              sta.has_rssi >> evidence >> sta.frames) || evidence > 4) {
            error = "Damaged station records"; return false;
        }
        sta.evidence = static_cast<wireless::StationEvidence>(evidence);
    }
    for (auto& probe : loaded.probes)
        if (!(in >> std::quoted(probe.ssid) >> std::quoted(probe.last_station) >>
              probe.frequency_mhz >> probe.rssi >> probe.has_rssi >> probe.requests)) {
            error = "Damaged probe records"; return false;
        }
    for (auto& ble : loaded.bluetooth)
        if (!(in >> std::quoted(ble.address) >> std::quoted(ble.name) >>
              std::quoted(ble.address_type) >> std::quoted(ble.type) >>
              std::quoted(ble.vendor) >> ble.rssi >> ble.sightings)) {
            error = "Damaged Bluetooth records"; return false;
        }
    session = std::move(loaded);
    return true;
}
std::vector<ExternalFile> list_pcap(const fs::path& mount) {
    std::vector<ExternalFile> files;
    for (const auto& folder : {fs::path{}, fs::path("Marauder/pcap")}) {
        const auto root = mount / folder;
        std::error_code ec;
        if (!folder.empty() && !fs::is_directory(fs::symlink_status(mount / "Marauder", ec))) continue;
        if (!fs::is_directory(fs::symlink_status(root, ec)) || ec) continue;
        for (fs::directory_iterator it(root, ec), end; !ec && it != end && files.size() < 256; it.increment(ec)) {
            if (!safe_regular(it->path()) || it->path().extension() != ".pcap") continue;
            const auto bytes = it->file_size(ec);
            if (ec || bytes > max_import_bytes) { ec.clear(); continue; }
            files.push_back({(folder / it->path().filename()).generic_string(), bytes});
        }
    }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
        return a.relative_path < b.relative_path;
    });
    return files;
}
bool read_pcap(const fs::path& path, Session& session, std::string& error,
               ImportProgress* progress) {
    if (progress) {
        std::error_code ec;
        progress->phase = 2;
        progress->done = 0;
        progress->total = fs::file_size(path, ec);
        if (ec) { error = "Cannot size PCAP"; return false; }
    }
    std::ifstream in(path, std::ios::binary);
    std::array<unsigned char, 4> magic{};
    if (!in.read(reinterpret_cast<char*>(magic.data()), magic.size())) {
        error = "Cannot read PCAP header"; return false;
    }
    const bool big = magic == std::array<unsigned char, 4>{0xa1, 0xb2, 0xc3, 0xd4} ||
                     magic == std::array<unsigned char, 4>{0xa1, 0xb2, 0x3c, 0x4d};
    if (!big && magic != std::array<unsigned char, 4>{0xd4, 0xc3, 0xb2, 0xa1} &&
        magic != std::array<unsigned char, 4>{0x4d, 0x3c, 0xb2, 0xa1}) {
        error = "Only classic PCAP is supported"; return false;
    }
    std::uint32_t version{}, snaplen{}, linktype{}, discard{};
    if (!read32(in, big, version) || !read32(in, big, discard) ||
        !read32(in, big, discard) || !read32(in, big, snaplen) ||
        !read32(in, big, linktype) || (version & 0xffff) != 2 ||
        (version >> 16) != 4 || !snaplen || snaplen > 65535 ||
        (linktype != 127 && linktype != 105)) {
        error = "Unsupported PCAP header or link type"; return false;
    }
    Session imported;
    std::unordered_map<std::string, std::size_t> aps, stations, probes;
    std::set<int> channels;
    std::array<std::uint8_t, 65543> packet{};
    std::uint32_t seconds{}, fraction{}, included{}, original{};
    std::size_t frames = 0;
    while (in.peek() != std::char_traits<char>::eof()) {
        if (progress && progress->cancel) { error = "Import canceled"; return false; }
        if (!read32(in, big, seconds) || !read32(in, big, fraction) ||
            !read32(in, big, included) || !read32(in, big, original) ||
            !included || included > snaplen || included > original) {
            error = "Damaged PCAP packet header"; return false;
        }
        const auto offset = linktype == 105 ? 8u : 0u;
        if (!in.read(reinterpret_cast<char*>(packet.data() + offset), included)) {
            error = "Truncated PCAP packet"; return false;
        }
        if (offset) {
            std::fill_n(packet.data(), 8, 0);
            packet[2] = 8;
        }
        collect(imported, packet.data(), included + offset, aps, stations, probes, channels);
        if (!imported.created) imported.created = seconds;
        ++frames;
        if (progress && (frames & 63u) == 0) {
            const auto position = in.tellg();
            if (position >= 0) progress->done = static_cast<std::uint64_t>(position);
        }
    }
    if (!in.eof()) { error = "PCAP read failed"; return false; }
    if (imported.access_points.empty() && imported.stations.empty() && imported.probes.empty()) {
        error = "No supported Wi-Fi frames in PCAP"; return false;
    }
    imported.channels.assign(channels.begin(), channels.end());
    for (auto& ap : imported.access_points) ap.vendor = wireless::vendor_for_mac(ap.bssid);
    for (auto& station : imported.stations) station.vendor = wireless::vendor_for_mac(station.mac);
    session = std::move(imported);
    if (progress) progress->done = progress->total.load();
    return true;
}
bool import_pcap(const fs::path& mount, const std::string& relative_path,
                 unsigned reserve_mib, Session& session, std::string& error,
                 ImportProgress* progress) {
    const auto files = list_pcap(mount);
    const auto selected = std::find_if(files.begin(), files.end(), [&](const auto& file) {
        return file.relative_path == relative_path;
    });
    if (selected == files.end()) { error = "PCAP not found on USB"; return false; }
    std::error_code ec;
    const auto root = pcap::directory();
    fs::create_directories(root, ec);
    if (ec) { error = "Cannot create PCAP folder"; return false; }
    const auto space = fs::space(root, ec);
    if (ec || space.available < selected->bytes + (std::uint64_t(reserve_mib) + 4) * 1048576ULL) {
        error = "Not enough local storage"; return false;
    }
    const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::string name = "import_" + std::to_string(stamp) + ".pcap";
    auto target = root / name;
    for (unsigned suffix = 1; fs::exists(target, ec) && suffix < 100; ++suffix) {
        name = "import_" + std::to_string(stamp) + "_" + std::to_string(suffix) + ".pcap";
        target = root / name;
    }
    if (ec || fs::exists(target)) { error = "Cannot name imported PCAP"; return false; }
    const auto temporary = root / (name + ".part");
    const auto source = mount / fs::path(relative_path);
    if (!safe_regular(source)) { error = "USB PCAP changed"; return false; }
    std::ifstream input(source, std::ios::binary);
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!input || !output) { error = "Could not open USB PCAP"; fs::remove(temporary, ec); return false; }
    if (progress) { progress->phase = 1; progress->total = selected->bytes; progress->done = 0; }
    std::array<char, 65536> buffer{};
    std::uint64_t copied = 0;
    while (copied < selected->bytes) {
        if (progress && progress->cancel) { error = "Import canceled"; break; }
        const auto chunk = static_cast<std::streamsize>(std::min<std::uint64_t>(buffer.size(), selected->bytes - copied));
        if (!input.read(buffer.data(), chunk) || !output.write(buffer.data(), chunk)) {
            error = "USB PCAP copy failed"; break;
        }
        copied += static_cast<std::uint64_t>(chunk);
        if (progress) progress->done = copied;
    }
    output.flush();
    if (!output.good()) error = "USB PCAP copy failed";
    output.close(); input.close();
    if (!error.empty()) { fs::remove(temporary, ec); return false; }
    Session imported;
    if (!read_pcap(temporary, imported, error, progress)) { fs::remove(temporary, ec); return false; }
    if (progress && progress->cancel) { error = "Import canceled"; fs::remove(temporary, ec); return false; }
    fs::rename(temporary, target, ec);
    if (ec) { error = "Cannot finish PCAP copy"; fs::remove(temporary, ec); return false; }
    imported.source = "USB PCAP";
    imported.adapter = "Recorded radio";
    imported.evidence_file = name;
    std::string saved;
    if (!save(imported, saved, error)) { fs::remove(target, ec); return false; }
    session = std::move(imported);
    return true;
}
} // namespace platform::recon
