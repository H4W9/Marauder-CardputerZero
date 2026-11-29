// SPDX-License-Identifier: AGPL-3.0-only
#include "csa_attack.h"
#include "deauth_attack.h"
#include "channel_survey.h"
#include <algorithm>
#include <unordered_set>
#include <utility>

namespace platform::wireless {
CsaPlan build_csa_plan(const std::vector<CsaCandidate>& candidates,
                       const std::vector<bool>& selected,
                       bool all_observed,
                       const std::vector<unsigned>& supported_frequencies,
                       unsigned seed,
                       std::size_t maximum_targets) {
    CsaPlan plan;
    std::vector<std::pair<unsigned, unsigned>> channels;
    for (const auto frequency : supported_frequencies) {
        const auto channel = channel_number(frequency);
        const auto entry = std::make_pair(frequency, channel);
        if (channel > 0 && channel <= 255 && std::find(channels.begin(), channels.end(), entry) == channels.end())
            channels.push_back(entry);
    }
    std::unordered_set<std::string> unique;
    bool requested = false;
    for (std::size_t i = 0; i < candidates.size() && plan.targets.size() < maximum_targets; ++i) {
        if (!all_observed && (i >= selected.size() || !selected[i])) continue;
        requested = true;
        const auto& candidate = candidates[i];
        if (!valid_unicast_mac(candidate.bssid) || !candidate.frequency_mhz || !candidate.channel ||
            candidate.channel > 255 || candidate.ssid.size() > 32 || !candidate.beacon_interval ||
            candidate.beacon_interval > 65535 || candidate.capability > 65535) continue;
        const auto band = candidate.frequency_mhz < 3000 ? 0 : candidate.frequency_mhz < 5925 ? 1 : 2;
        if (band == 2) continue; // Extended/6 GHz CSA needs an operating class not carried by legacy CSA.
        std::vector<std::pair<unsigned, unsigned>> alternatives;
        for (const auto& [frequency, channel] : channels) {
            const auto candidate_band = frequency < 3000 ? 0 : frequency < 5925 ? 1 : 2;
            if (candidate_band == band && channel != candidate.channel) alternatives.emplace_back(frequency, channel);
        }
        if (alternatives.empty()) continue;
        if (!unique.insert(candidate.bssid).second) continue;
        CsaTarget target;
        static_cast<CsaCandidate&>(target) = candidate;
        const auto alternative = alternatives[(seed + static_cast<unsigned>(i) * 17u) % alternatives.size()];
        target.target_frequency_mhz = alternative.first;
        target.target_channel = alternative.second;
        plan.targets.push_back(std::move(target));
    }
    if (plan.targets.empty()) plan.error = !requested ? "Select at least one access point" :
        "Selected AP/channel unsupported";
    return plan;
}
}
