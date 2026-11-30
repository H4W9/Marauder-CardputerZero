// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <string_view>
#include <vector>

namespace model {

enum class ReconSort { Seen, Recent, Signal, Name, Channel };

struct ReconListEntry {
    std::string_view name, address, vendor;
    int channel{};
    int rssi{};
    bool has_rssi{};
    std::uint32_t last_seen{};
};

inline char ascii_lower(char ch) {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch;
}

inline bool recon_contains(std::string_view text, std::string_view query) {
    return std::search(text.begin(), text.end(), query.begin(), query.end(),
        [](char left, char right) { return ascii_lower(left) == ascii_lower(right); }) != text.end();
}

inline bool recon_name_before(std::string_view left, std::string_view right) {
    return std::lexicographical_compare(left.begin(), left.end(), right.begin(), right.end(),
        [](char a, char b) { return ascii_lower(a) < ascii_lower(b); });
}

inline std::vector<std::size_t> recon_order(const std::vector<ReconListEntry>& entries,
                                            std::string_view query, ReconSort sort,
                                            std::uint32_t now) {
    std::vector<std::size_t> order;
    order.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& item = entries[i];
        if (recon_contains(item.name, query) || recon_contains(item.address, query) ||
            recon_contains(item.vendor, query)) order.push_back(i);
    }
    std::stable_sort(order.begin(), order.end(), [&](std::size_t left, std::size_t right) {
        const auto& a = entries[left];
        const auto& b = entries[right];
        switch (sort) {
            case ReconSort::Recent: return now - a.last_seen < now - b.last_seen;
            case ReconSort::Signal:
                if (a.has_rssi != b.has_rssi) return a.has_rssi;
                return a.has_rssi && a.rssi != b.rssi && a.rssi > b.rssi;
            case ReconSort::Name: return recon_name_before(a.name, b.name);
            case ReconSort::Channel:
                if (!a.channel) return false;
                return !b.channel || a.channel < b.channel;
            case ReconSort::Seen: return false;
        }
        return false;
    });
    return order;
}

inline const char* recon_sort_label(ReconSort sort) {
    switch (sort) {
        case ReconSort::Seen: return "SEEN";
        case ReconSort::Recent: return "NEW";
        case ReconSort::Signal: return "SIGNAL";
        case ReconSort::Name: return "NAME";
        case ReconSort::Channel: return "CHANNEL";
    }
    return "SEEN";
}

} // namespace model
