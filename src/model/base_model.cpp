/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 * SPDX-License-Identifier: MIT
 */

#include "base_model.h"
#include "../platform/map_packs.h"

#include <cstdlib>
#include <algorithm>
#include <charconv>
#include <iterator>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <sys/stat.h>
#include <cstdio>

namespace model {
namespace {
std::filesystem::path preference_path(const char* key) {
    std::filesystem::path root;
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) root = xdg;
    else if (const char* home = std::getenv("HOME"); home && *home) root = std::filesystem::path(home) / ".config";
    else if (const char* appdata = std::getenv("APPDATA"); appdata && *appdata) root = appdata;
    if (root.empty()) return {};
    return root / "marauder-cardputerzero" / key;
}

std::string read_value(const char* key) {
    std::ifstream input(preference_path(key));
    std::string value;
    input >> value;
    return value;
}

bool save_value(const char* key, const std::string& value) {
    const auto path = preference_path(key);
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    std::ofstream file(path, std::ios::trunc);
    file << value << '\n';
    file.close();
    return !file.fail();
}
}

static std::filesystem::path credential_path(Credential field) {
    switch (field) {
        case Credential::WigleName: return preference_path("wigle-api-name");
        case Credential::WigleToken: return preference_path("wigle-api-token");
        case Credential::WdgKey: return preference_path("wdgwars-api-key");
    }
    return {};
}

bool credential_saved(Credential field) {
    struct stat info{};
    const auto path = credential_path(field);
    return lstat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0;
}

static bool replace_preference(const std::filesystem::path& path, const std::string& value) {
    if (path.empty()) return false;
    if (value.empty()) return unlink(path.c_str()) == 0 || errno == ENOENT;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    auto temp = path.string() + ".XXXXXX";
    const int fd = mkstemp(temp.data());
    if (fd < 0) return false;
    const bool written = write(fd, value.data(), value.size()) == static_cast<ssize_t>(value.size()) && fsync(fd) == 0;
    const bool closed = close(fd) == 0;
    if (written && closed && rename(temp.c_str(), path.c_str()) == 0) return true;
    unlink(temp.c_str());
    return false;
}

namespace {
template <typename T>
bool parse_number(const std::string& text, T& value) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size();
}

std::filesystem::path geofence_path(std::size_t index) {
    return preference_path(("geofence-" + std::to_string(index)).c_str());
}

Geofence load_geofence(std::size_t index) {
    std::ifstream input(geofence_path(index));
    std::string enabled, latitude, longitude, radius, name;
    Geofence fence;
    if (!std::getline(input, enabled) || !std::getline(input, latitude) ||
        !std::getline(input, longitude) || !std::getline(input, radius) ||
        !std::getline(input, name) || (enabled != "0" && enabled != "1") ||
        !parse_number(latitude, fence.latitude_e7) ||
        !parse_number(longitude, fence.longitude_e7) ||
        !parse_number(radius, fence.radius_feet)) return {};
    fence.enabled = enabled == "1";
    fence.name = std::move(name);
    return valid_geofence(fence) ? fence : Geofence{};
}
} // namespace

bool store_credential(Credential field, const std::string& value) {
    return replace_preference(credential_path(field), value);
}

std::string saved_gps_id() {
    const auto id = read_value("gps-receiver");
    return id.size() == 64 && id.find_first_not_of("0123456789abcdef") == std::string::npos ? id : "";
}

bool save_gps_id(const std::string& id) {
    return replace_preference(preference_path("gps-receiver"), id);
}

const char* battery_display_name(BatteryDisplay mode) {
    switch (mode) {
        case BatteryDisplay::Icon: return "Icon";
        case BatteryDisplay::Percent: return "Percentage";
        default: return "Both";
    }
}

namespace {
constexpr unsigned brightness_levels[] = {0, 25, 50, 75, 100};
constexpr unsigned dim_delays[] = {0, 30, 60, 120, 300};
constexpr unsigned reserves[] = {64, 128, 256, 512, 0};
constexpr unsigned wardrive_dwell_levels[] = {650, 300, 1000, 1500};
constexpr unsigned wardrive_priority_profiles[] = {0, 1, 2, 3, 4};

template <size_t N>
unsigned load_choice(const char* key, const unsigned (&options)[N]) {
    const auto value = read_value(key);
    for (auto option : options) if (value == std::to_string(option)) return option;
    return options[0];
}

template <size_t N>
bool cycle_choice(const char* key, unsigned& current, const unsigned (&options)[N]) {
    const auto index = std::find(std::begin(options), std::end(options), current) - options;
    const auto next = options[(index + 1) % N];
    if (!save_value(key, std::to_string(next))) return false;
    current = next;
    return true;
}
}

bool BaseModel::cycle_brightness() { return cycle_choice("brightness", brightness_, brightness_levels); }
bool BaseModel::cycle_dim() { return cycle_choice("idle-seconds", dim_seconds_, dim_delays); }
bool BaseModel::cycle_reserve() { return cycle_choice("reserve-mib", reserve_mib_, reserves); }
bool BaseModel::cycle_wardrive_dwell() {
    return cycle_choice("wardrive-dwell-ms", wardrive_dwell_ms_, wardrive_dwell_levels);
}
bool BaseModel::cycle_wardrive_priority() {
    return cycle_choice("wardrive-priority", wardrive_priority_, wardrive_priority_profiles);
}
bool BaseModel::cycle_wardrive_adapters() {
    if (!save_value("wardrive-all-idle", wardrive_all_idle_adapters_ ? "off" : "on")) return false;
    wardrive_all_idle_adapters_ = !wardrive_all_idle_adapters_;
    return true;
}
bool BaseModel::save_geofence(std::size_t index, const Geofence& fence) {
    if (index >= geofences_.size() || !valid_geofence(fence)) return false;
    const auto value = std::string(fence.enabled ? "1\n" : "0\n") +
        std::to_string(fence.latitude_e7) + "\n" + std::to_string(fence.longitude_e7) + "\n" +
        std::to_string(fence.radius_feet) + "\n" + fence.name + "\n";
    if (!replace_preference(geofence_path(index), value)) return false;
    geofences_[index] = fence;
    return true;
}
bool BaseModel::delete_geofence(std::size_t index) {
    if (index >= geofences_.size() || !replace_preference(geofence_path(index), "")) return false;
    geofences_[index] = {};
    return true;
}
bool BaseModel::set_monitor_preference(const std::string& stable_id, bool enabled) {
    if (stable_id.empty() || stable_id.size() > 256 || stable_id.find_first_of("\r\n") != std::string::npos ||
        stable_id.rfind("ifindex:", 0) == 0) return false;
    auto next = monitor_preferences_;
    if (enabled) next.insert(stable_id);
    else next.erase(stable_id);
    std::string data;
    for (const auto& id : next) data += id + "\n";
    if (!replace_preference(preference_path("monitor-adapters"), data)) return false;
    monitor_preferences_ = std::move(next);
    return true;
}
bool BaseModel::set_trusted_profile(const std::string& uuid) {
    if (!save_value("trusted-wifi-uuid", uuid)) return false;
    trusted_profile_ = uuid;
    return true;
}

BaseModel::BaseModel() {
    for (std::size_t i = 0; i < geofences_.size(); ++i) geofences_[i] = load_geofence(i);
    std::ifstream selection(preference_path("wifi-adapter"));
    std::getline(selection, selected_adapter_id_);
    selected_bluetooth_id_ = read_value("bluetooth-adapter");
    std::ifstream saved_monitors(preference_path("monitor-adapters"));
    std::string monitor_id;
    while (std::getline(saved_monitors, monitor_id))
        if (!monitor_id.empty() && monitor_id.size() <= 256 &&
            monitor_id.rfind("ifindex:", 0) != 0 && monitor_id.find('\r') == std::string::npos)
            monitor_preferences_.insert(monitor_id);
    brightness_ = load_choice("brightness", brightness_levels);
    dim_seconds_ = load_choice("idle-seconds", dim_delays);
    reserve_mib_ = load_choice("reserve-mib", reserves);
    wardrive_dwell_ms_ = load_choice("wardrive-dwell-ms", wardrive_dwell_levels);
    wardrive_priority_ = load_choice("wardrive-priority", wardrive_priority_profiles);
    wardrive_all_idle_adapters_ = read_value("wardrive-all-idle") != "off";
    trusted_profile_ = read_value("trusted-wifi-uuid");
    traffic_monitor_source_ = read_value("traffic-graph-source") != "adapter";
    documents_ = read_value("screenshot-folder") == "Documents";
    const auto cache = read_value("image-cache-kib");
    if (cache == "256") cache_kib_ = 256;
    if (cache == "1024") cache_kib_ = 1024;
    const auto value = read_value("battery-display");
    if (value == "Icon") battery_display_ = BatteryDisplay::Icon;
    else if (value == "Percentage") battery_display_ = BatteryDisplay::Percent;
    censor_enabled_ = read_value("censor-display") == "on";
    const auto zoom = read_value("map-zoom");
    if (!zoom.empty() && zoom.size() <= 2 && zoom.find_first_not_of("0123456789") == std::string::npos) {
        const auto value = static_cast<unsigned>(std::stoul(zoom));
        if (value >= 1 && value <= 16) map_zoom_ = value;
    }
    const auto saved_pack = read_value("map-pack");
    if (!saved_pack.empty() && saved_pack.size() <= 2 && saved_pack.find_first_not_of("0123456789") == std::string::npos) {
        const auto value = static_cast<unsigned>(std::stoul(saved_pack));
        if (value < platform::maps::pack_count()) map_pack_ = value;
    }
}

bool BaseModel::set_map_zoom(unsigned zoom) {
    if (zoom < 1 || zoom > 16 || !save_value("map-zoom", std::to_string(zoom))) return false;
    map_zoom_ = zoom;
    return true;
}
bool BaseModel::set_map_pack(unsigned pack) {
    if (pack >= platform::maps::pack_count() || !save_value("map-pack", std::to_string(pack))) return false;
    map_pack_ = pack;
    return true;
}

bool BaseModel::toggle_censor() {
    if (!save_value("censor-display", censor_enabled_ ? "off" : "on")) return false;
    censor_enabled_ = !censor_enabled_;
    return true;
}

bool BaseModel::cycle_traffic_source() {
    if (!save_value("traffic-graph-source", traffic_monitor_source_ ? "adapter" : "monitor")) return false;
    traffic_monitor_source_ = !traffic_monitor_source_;
    return true;
}

void BaseModel::cycle_battery_display() {
    switch (battery_display_) {
        case BatteryDisplay::Both: battery_display_ = BatteryDisplay::Icon; break;
        case BatteryDisplay::Icon: battery_display_ = BatteryDisplay::Percent; break;
        case BatteryDisplay::Percent: battery_display_ = BatteryDisplay::Both; break;
    }
    save_value("battery-display", battery_display_name(battery_display_));
}


bool BaseModel::cycle_storage() {
    if (!save_value("screenshot-folder", documents_ ? "Pictures" : "Documents")) return false;
    documents_ = !documents_;
    return true;
}

bool BaseModel::cycle_cache() {
    const unsigned next = cache_kib_ == 0 ? 256 : cache_kib_ == 256 ? 1024 : 0;
    if (!save_value("image-cache-kib", std::to_string(next))) return false;
    cache_kib_ = next;
    return true;
}

const char* BaseModel::app_title() const { return "Marauder"; }
bool BaseModel::dark_mode() const { return true; }
AppPage BaseModel::current_page() const { return current_page_; }
void BaseModel::set_current_page(AppPage page) { current_page_ = page; }
void BaseModel::toggle_page() {
    switch (current_page_) {
        case AppPage::Dashboard:
            current_page_ = AppPage::Adapters;
            break;
        case AppPage::Adapters:
            current_page_ = AppPage::WifiScan;
            break;
        case AppPage::WifiScan:
            current_page_ = AppPage::Diagnostics;
            break;
        case AppPage::Traffic:
        case AppPage::WifiChannels:
        case AppPage::Pwnagotchi:
        case AppPage::BluetoothActivity:
        case AppPage::EvilPortal:
        case AppPage::PortalCredentials:
        case AppPage::RadioSetup:
        case AppPage::BluetoothAdapters:
        case AppPage::PcapFiles:
        case AppPage::WardriveFiles:
        case AppPage::PortalFiles:
        case AppPage::RemoteId:
        case AppPage::GpsTool:
        case AppPage::MapPacks:
        case AppPage::BluetoothCapture:
        case AppPage::CredentialImport:
        case AppPage::ReconSessions:
        case AppPage::Activity:
        case AppPage::Updates:
        case AppPage::Diagnostics:
            current_page_ = AppPage::Dashboard;
            break;
    }
}
const std::string& BaseModel::selected_adapter_id() const { return selected_adapter_id_; }
bool BaseModel::set_selected_adapter_id(std::string stable_id) {
    if (!replace_preference(preference_path("wifi-adapter"), stable_id.rfind("ifindex:", 0) == 0 ? "" : stable_id)) return false;
    selected_adapter_id_ = std::move(stable_id);
    return true;
}
bool BaseModel::set_selected_bluetooth_id(std::string stable_id) {
    if (stable_id.size() != 64 || stable_id.find_first_not_of("0123456789abcdef") != std::string::npos ||
        !save_value("bluetooth-adapter", stable_id)) return false;
    selected_bluetooth_id_ = std::move(stable_id);
    return true;
}

} // namespace model
