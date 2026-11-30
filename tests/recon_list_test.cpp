// SPDX-License-Identifier: AGPL-3.0-only
#include "recon_list.h"

#include <vector>

int main() {
    using model::ReconListEntry;
    using model::ReconSort;
    const std::vector<ReconListEntry> entries = {
        {"Cafe", "AA:00", "Acme", 11, -73, true, 100},
        {"home", "BB:00", "Other", 1, -42, true, 200},
        {"Guest", "CC:00", "Acme", 6, 0, false, 150},
    };
    const auto check = [&](ReconSort sort, std::vector<std::size_t> expected) {
        return model::recon_order(entries, "", sort, 250) == expected;
    };
    if (!check(ReconSort::Seen, {0, 1, 2}) ||
        !check(ReconSort::Recent, {1, 2, 0}) ||
        !check(ReconSort::Signal, {1, 0, 2}) ||
        !check(ReconSort::Name, {0, 2, 1}) ||
        !check(ReconSort::Channel, {1, 2, 0})) return 1;
    if (model::recon_order(entries, "aCmE", ReconSort::Seen, 250) !=
        std::vector<std::size_t>{0, 2}) return 2;
    if (model::recon_order(entries, "bb:00", ReconSort::Seen, 250) !=
        std::vector<std::size_t>{1}) return 3;
    if (model::recon_order(entries, "missing", ReconSort::Seen, 250).size()) return 4;
    const std::vector<ReconListEntry> wrapped = {
        {"old", "", "", 0, 0, false, 0xfffffff0u},
        {"new", "", "", 0, 0, false, 4u},
    };
    if (model::recon_order(wrapped, "", ReconSort::Recent, 8u) !=
        std::vector<std::size_t>{1, 0}) return 5;
}
