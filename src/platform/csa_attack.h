// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace platform::wireless {
struct CsaCandidate {
    std::string bssid;
    std::string ssid;
    unsigned frequency_mhz{};
    unsigned channel{};
    unsigned beacon_interval{100};
    unsigned capability{0x0031};
};
struct CsaTarget : CsaCandidate { unsigned target_frequency_mhz{}; unsigned target_channel{}; };
struct CsaPlan {
    std::vector<CsaTarget> targets;
    std::string error;
};
CsaPlan build_csa_plan(const std::vector<CsaCandidate>& candidates,
                       const std::vector<bool>& selected,
                       bool all_observed,
                       const std::vector<unsigned>& supported_frequencies,
                       unsigned seed,
                       std::size_t maximum_targets = 16);
}
