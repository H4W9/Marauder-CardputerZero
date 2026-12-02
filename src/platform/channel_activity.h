// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "raw_wifi.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace platform::wireless {
struct ChannelActivity {
    unsigned mhz{};
    uint64_t frames{}, beacons{}, probes{}, data{};
    unsigned last_rate{};
};

class ChannelActivityStore {
public:
    void reset(const std::vector<unsigned>& frequencies) {
        rows_.clear();
        for (const auto frequency : frequencies)
            rows_.push_back({frequency});
        visit_frequency_ = visit_start_ms_ = 0;
        visit_frames_ = 0;
    }
    void tuned(unsigned frequency, uint32_t now_ms) {
        if (visit_frequency_ == frequency) return;
        if (visit_frequency_ && now_ms > visit_start_ms_) {
            auto it = row(visit_frequency_);
            if (it != rows_.end())
                it->last_rate = static_cast<unsigned>(std::min<uint64_t>(9999,
                    (it->frames - visit_frames_) * 1000 / (now_ms - visit_start_ms_)));
        }
        visit_frequency_ = frequency;
        visit_start_ms_ = now_ms;
        const auto it = row(frequency);
        visit_frames_ = it == rows_.end() ? 0 : it->frames;
    }
    void observe(unsigned frequency, FrameKind kind) {
        ChannelActivity counts{};
        counts.frames = 1;
        counts.beacons = kind == FrameKind::Beacon;
        counts.probes = kind == FrameKind::Probe;
        counts.data = kind == FrameKind::Data;
        add(frequency, counts);
    }
    void add(unsigned frequency, const ChannelActivity& counts) {
        auto it = row(frequency);
        if (it == rows_.end()) return;
        it->frames += counts.frames;
        it->beacons += counts.beacons;
        it->probes += counts.probes;
        it->data += counts.data;
    }
    std::vector<ChannelActivity> snapshot(uint32_t now_ms) const {
        auto result = rows_;
        if (visit_frequency_ && now_ms > visit_start_ms_) {
            auto it = std::find_if(result.begin(), result.end(), [&](const auto& item) {
                return item.mhz == visit_frequency_;
            });
            if (it != result.end()) it->last_rate = static_cast<unsigned>(std::min<uint64_t>(9999,
                (it->frames - visit_frames_) * 1000 / (now_ms - visit_start_ms_)));
        }
        return result;
    }
private:
    std::vector<ChannelActivity>::iterator row(unsigned frequency) {
        return std::find_if(rows_.begin(), rows_.end(), [&](const auto& item) {
            return item.mhz == frequency;
        });
    }
    std::vector<ChannelActivity> rows_;
    unsigned visit_frequency_{};
    uint32_t visit_start_ms_{};
    uint64_t visit_frames_{};
};
}
