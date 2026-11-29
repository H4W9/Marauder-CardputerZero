// SPDX-License-Identifier: AGPL-3.0-only
#include "csa_attack.h"
#include <algorithm>
#include <cassert>

int main() {
    using namespace platform::wireless;
    std::vector<CsaCandidate> candidates{
        {"02:11:22:33:44:55", "Lab", 2437, 6, 100, 0x0431},
        {"02:aa:bb:cc:dd:ee", "Five", 5180, 36, 200, 0x0011},
    };
    const std::vector<unsigned> frequencies{2412, 2437, 2462, 5180, 5200};
    auto selected = build_csa_plan(candidates, {true, false}, false, frequencies, 0);
    assert(selected.error.empty() && selected.targets.size() == 1);
    assert(selected.targets[0].bssid == candidates[0].bssid);
    assert(selected.targets[0].target_channel != selected.targets[0].channel);
    assert(selected.targets[0].target_frequency_mhz != selected.targets[0].frequency_mhz);
    assert(selected.targets[0].target_frequency_mhz < 3000);
    assert(selected.targets[0].beacon_interval == 100);

    auto all = build_csa_plan(candidates, {}, true, frequencies, 3);
    assert(all.error.empty() && all.targets.size() == 2);
    for (const auto& target : all.targets) assert(target.target_channel != target.channel);

    auto none = build_csa_plan(candidates, {false, false}, false, frequencies, 0);
    assert(!none.error.empty() && none.targets.empty());
    auto unavailable = build_csa_plan({candidates[0]}, {true}, false, {2437}, 0);
    assert(!unavailable.error.empty());
    auto bounded = build_csa_plan(candidates, {}, true, frequencies, 0, 1);
    assert(bounded.targets.size() == 1);
    auto six = build_csa_plan({{"02:11:22:33:44:55", "Six", 5955, 1, 100, 0x31}},
                              {true}, false, {5955, 5975}, 0);
    assert(!six.error.empty() && six.targets.empty());
    return 0;
}
