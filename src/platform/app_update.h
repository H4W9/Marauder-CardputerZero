// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <string>
#include <vector>

namespace platform::update {
struct Result {
    std::string state;
    std::string current;
    std::string latest;
    std::string message;
    std::vector<std::string> notes;
};
Result check();
Result install();
}
