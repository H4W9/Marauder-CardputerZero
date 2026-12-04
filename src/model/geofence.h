// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace model {
constexpr std::size_t kMaxGeofences = 10;

struct Geofence {
    std::string name;
    int32_t latitude_e7{};
    int32_t longitude_e7{};
    unsigned radius_feet{528};
    bool enabled{};
};

struct GeofenceHit {
    std::size_t index{};
    double distance_feet{};
    bool inside{};
};

bool valid_geofence(const Geofence& fence);
bool parse_geofence_coordinate(std::string_view text, bool latitude, int32_t& e7);
bool parse_geofence_radius(std::string_view text, unsigned& feet);
double geofence_distance_feet(int32_t latitude_e7, int32_t longitude_e7,
                              int32_t center_latitude_e7, int32_t center_longitude_e7);
std::optional<GeofenceHit> nearest_geofence(const std::array<Geofence, kMaxGeofences>& fences,
                                             int32_t latitude_e7, int32_t longitude_e7);
std::string geofence_distance_label(double feet);
} // namespace model
