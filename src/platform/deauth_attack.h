// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace platform::wireless {
enum class DeauthScope { SelectedStations, AllStations, Broadcast };

struct DeauthPlan {
    std::string bssid;
    std::vector<std::string> targets;
    std::string error;
};

bool valid_unicast_mac(const std::string& mac);
bool should_start_deauth_discovery(bool scan_running, bool inventory_empty);

DeauthPlan build_deauth_plan(const std::string& bssid,
                             const std::vector<std::string>& observed,
                             const std::vector<bool>& selected,
                             DeauthScope scope,
                             std::size_t maximum_targets = 32);
}
