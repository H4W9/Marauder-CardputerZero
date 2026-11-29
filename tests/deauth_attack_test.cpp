// SPDX-License-Identifier: AGPL-3.0-only
#include "deauth_attack.h"
#include <cassert>

int main() {
    assert(platform::wireless::should_start_deauth_discovery(false, true));
    assert(!platform::wireless::should_start_deauth_discovery(false, false));
    assert(!platform::wireless::should_start_deauth_discovery(true, true));
    assert(!platform::wireless::should_start_deauth_discovery(true, false));
    using namespace platform::wireless;
    assert(valid_unicast_mac("02:11:22:33:44:55"));
    assert(!valid_unicast_mac("ff:ff:ff:ff:ff:ff"));
    assert(!valid_unicast_mac("01:11:22:33:44:55"));
    const std::vector<std::string> stations{"02:aa:bb:cc:dd:01", "02:aa:bb:cc:dd:02",
                                             "02:aa:bb:cc:dd:02", "ff:ff:ff:ff:ff:ff"};
    const std::vector<bool> selected{true, false, true, true};
    auto plan = build_deauth_plan("02:13:37:12:34:56", stations, selected, DeauthScope::SelectedStations);
    assert(plan.error.empty() && plan.targets.size() == 2);
    plan = build_deauth_plan("02:13:37:12:34:56", stations, {}, DeauthScope::AllStations);
    assert(plan.error.empty() && plan.targets.size() == 2);
    plan = build_deauth_plan("02:13:37:12:34:56", {}, {}, DeauthScope::Broadcast);
    assert(plan.error.empty() && plan.targets.size() == 1 && plan.targets[0] == "ff:ff:ff:ff:ff:ff");
    plan = build_deauth_plan("ff:ff:ff:ff:ff:ff", stations, selected, DeauthScope::SelectedStations);
    assert(!plan.error.empty());
}
