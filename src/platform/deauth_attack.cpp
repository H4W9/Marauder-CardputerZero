// SPDX-License-Identifier: AGPL-3.0-only
#include "deauth_attack.h"
#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace platform::wireless {
namespace {
bool hex(char value) { return std::isxdigit(static_cast<unsigned char>(value)) != 0; }
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}
}

bool valid_unicast_mac(const std::string& mac) {
    if (mac.size() != 17) return false;
    for (std::size_t i = 0; i < mac.size(); ++i) {
        if ((i + 1) % 3 == 0) { if (mac[i] != ':') return false; }
        else if (!hex(mac[i])) return false;
    }
    const auto first = static_cast<unsigned>(std::stoul(mac.substr(0, 2), nullptr, 16));
    return (first & 1u) == 0 && lower(mac) != "00:00:00:00:00:00";
}

bool should_start_deauth_discovery(bool scan_running, bool inventory_empty) {
    return !scan_running && inventory_empty;
}

DeauthPlan build_deauth_plan(const std::string& bssid,
                             const std::vector<std::string>& observed,
                             const std::vector<bool>& selected,
                             DeauthScope scope,
                             std::size_t maximum_targets) {
    DeauthPlan plan;
    plan.bssid = lower(bssid);
    if (!valid_unicast_mac(plan.bssid)) { plan.error = "Invalid AP address"; return plan; }
    if (scope == DeauthScope::Broadcast) {
        plan.targets.push_back("ff:ff:ff:ff:ff:ff");
        return plan;
    }
    std::unordered_set<std::string> unique;
    for (std::size_t i = 0; i < observed.size() && plan.targets.size() < maximum_targets; ++i) {
        if (scope == DeauthScope::SelectedStations && (i >= selected.size() || !selected[i])) continue;
        const auto target = lower(observed[i]);
        if (target != plan.bssid && valid_unicast_mac(target) && unique.insert(target).second)
            plan.targets.push_back(target);
    }
    if (plan.targets.empty()) plan.error = scope == DeauthScope::AllStations ?
        "No observed stations" : "Select at least one station";
    return plan;
}
}
