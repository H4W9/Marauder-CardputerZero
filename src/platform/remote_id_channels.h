// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <vector>

namespace platform::remote_id {
// Wi-Fi NAN Remote ID uses social channel 6 and may use channel 149 on
// dual-band radios. Stay on channel 6 longer, matching the Pager receiver's
// fixed-channel behavior while still listening on 149 when available.
inline std::vector<unsigned> scan_frequencies(const std::vector<unsigned>& supported) {
    std::vector<unsigned> result;
    for (const unsigned frequency : {2437u, 5745u}) {
        if (std::find(supported.begin(), supported.end(), frequency) != supported.end())
            result.push_back(frequency);
    }
    return result;
}

inline unsigned dwell_ms(unsigned frequency) {
    return frequency == 2437 ? 3000u : 1000u;
}
}
