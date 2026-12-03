// SPDX-License-Identifier: AGPL-3.0-only
#include "geofence.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace model {
namespace {
bool parse_decimal(std::string_view text, double& value) {
    if (text.empty()) return false;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() && std::isfinite(value);
}
}

bool parse_geofence_coordinate(std::string_view text, bool latitude, int32_t& e7) {
    double degrees{};
    if (!parse_decimal(text, degrees) || std::abs(degrees) > (latitude ? 90.0 : 180.0)) return false;
    e7 = static_cast<int32_t>(std::llround(degrees * 1e7));
    return true;
}

bool parse_geofence_radius(std::string_view text, unsigned& feet) {
    double miles{};
    if (!parse_decimal(text, miles) || miles < 0.01 || miles > 10.0) return false;
    feet = static_cast<unsigned>(std::lround(miles * 5280));
    return true;
}

bool valid_geofence(const Geofence& fence) {
    if (fence.name.empty() || fence.name.size() > 32 || fence.radius_feet < 53 ||
        fence.radius_feet > 52800 || std::abs(static_cast<int64_t>(fence.latitude_e7)) > 900000000 ||
        std::abs(static_cast<int64_t>(fence.longitude_e7)) > 1800000000) return false;
    return std::all_of(fence.name.begin(), fence.name.end(), [](unsigned char c) { return c >= 32 && c <= 126; });
}

double geofence_distance_feet(int32_t latitude_e7, int32_t longitude_e7,
                              int32_t center_latitude_e7, int32_t center_longitude_e7) {
    constexpr double radians_per_e7 = 3.14159265358979323846 / 1800000000.0;
    constexpr double earth_radius_feet = 6371000.0 * 3.280839895;
    const double lat1 = latitude_e7 * radians_per_e7;
    const double lat2 = center_latitude_e7 * radians_per_e7;
    const double dlat = (center_latitude_e7 - latitude_e7) * radians_per_e7;
    const double dlon = (center_longitude_e7 - longitude_e7) * radians_per_e7;
    const double haversine = std::pow(std::sin(dlat / 2), 2) +
        std::cos(lat1) * std::cos(lat2) * std::pow(std::sin(dlon / 2), 2);
    return 2 * earth_radius_feet * std::asin(std::sqrt(std::clamp(haversine, 0.0, 1.0)));
}

std::optional<GeofenceHit> nearest_geofence(const std::array<Geofence, kMaxGeofences>& fences,
                                             int32_t latitude_e7, int32_t longitude_e7) {
    std::optional<GeofenceHit> nearest;
    for (std::size_t i = 0; i < fences.size(); ++i) {
        const auto& fence = fences[i];
        if (!fence.enabled || !valid_geofence(fence)) continue;
        const double feet = geofence_distance_feet(latitude_e7, longitude_e7,
                                                    fence.latitude_e7, fence.longitude_e7);
        const bool inside = feet <= fence.radius_feet;
        if (!nearest || (inside && !nearest->inside) ||
            (inside == nearest->inside && feet < nearest->distance_feet))
            nearest = GeofenceHit{i, feet, inside};
    }
    return nearest;
}

std::string geofence_distance_label(double feet) {
    char label[24]{};
    if (feet < 1000) std::snprintf(label, sizeof(label), "%.0fft", feet);
    else std::snprintf(label, sizeof(label), "%.2fmi", feet / 5280.0);
    return label;
}
} // namespace model
