// SPDX-License-Identifier: AGPL-3.0-only
#include "base_model.h"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>

int main() {
    char path[] = "/tmp/marauder-geofence-XXXXXX";
    const auto* root = mkdtemp(path);
    assert(root && setenv("XDG_CONFIG_HOME", root, 1) == 0);

    int32_t coordinate{};
    unsigned radius{};
    assert(model::parse_geofence_coordinate("-90", true, coordinate) && coordinate == -900000000);
    assert(model::parse_geofence_coordinate("180.0000000", false, coordinate) && coordinate == 1800000000);
    assert(!model::parse_geofence_coordinate("90.1", true, coordinate));
    assert(!model::parse_geofence_coordinate("nan", true, coordinate));
    assert(!model::parse_geofence_coordinate("12oops", true, coordinate));
    assert(model::parse_geofence_radius("0.10", radius) && radius == 528);
    assert(!model::parse_geofence_radius("0", radius));
    assert(!model::parse_geofence_radius("10.1", radius));

    model::Geofence narrow{"Home", 0, 0, 53, true};
    model::Geofence wide{"Park", 100000, 0, 5280, true};
    model::BaseModel settings;
    assert(settings.save_geofence(0, narrow));
    assert(settings.save_geofence(9, wide));
    assert(!settings.save_geofence(10, narrow));
    assert(!settings.save_geofence(1, {"Bad\nname", 0, 0, 528, true}));
    assert(model::nearest_geofence(settings.geofences(), 0, 0)->index == 0);
    const auto overlapping = model::nearest_geofence(settings.geofences(), 2000, 0);
    assert(overlapping && overlapping->inside && overlapping->index == 9);
    assert(model::geofence_distance_feet(0, 0, 0, 0) < 1);
    assert(std::abs(model::geofence_distance_feet(0, 0, 10000000, 0) / 5280 - 69.1) < 0.5);
    assert(model::geofence_distance_label(842) == "842ft");
    assert(model::geofence_distance_label(3274) == "0.62mi");

    model::BaseModel reopened;
    assert(reopened.geofences()[0].name == "Home");
    assert(reopened.geofences()[9].name == "Park");
    assert(reopened.delete_geofence(0));
    assert(!model::BaseModel{}.geofences()[0].enabled);
    assert(model::nearest_geofence(model::BaseModel{}.geofences(), 2000, 0)->index == 9);
    std::filesystem::remove_all(root);
}
