// SPDX-License-Identifier: AGPL-3.0-only
#include "remote_id_channels.h"
#include <cassert>
#include <vector>

int main() {
    using platform::remote_id::scan_frequencies;
    assert((scan_frequencies({2412, 2437, 2462, 5180, 5745, 5955}) ==
            std::vector<unsigned>{2437, 5745}));
    assert((scan_frequencies({2412, 2437, 2462}) == std::vector<unsigned>{2437}));
    assert((scan_frequencies({5745, 5180}) == std::vector<unsigned>{5745}));
    assert(scan_frequencies({2412, 2462, 5180}).empty());
    assert(platform::remote_id::dwell_ms(2437) > platform::remote_id::dwell_ms(5745));
}
