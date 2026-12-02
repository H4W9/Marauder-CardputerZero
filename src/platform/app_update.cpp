// SPDX-License-Identifier: AGPL-3.0-only
#include "app_update.h"
#include <array>
#include <cstdio>
#include <cstring>

namespace platform::update {
namespace {
Result run(const char* command) {
#if defined(__linux__) && !USE_DESKTOP
    Result result;
    FILE* pipe = popen(command, "r");
    if (!pipe) return {"error", {}, {}, "Could not start updater", {}};
    std::array<char, 256> line{};
    while (std::fgets(line.data(), line.size(), pipe)) {
        std::string value(line.data());
        while (!value.empty() && (value.back() == '\n' || value.back() == '\r')) value.pop_back();
        if (value.rfind("STATE ", 0) == 0) result.state = value.substr(6);
        else if (value.rfind("CURRENT ", 0) == 0) result.current = value.substr(8);
        else if (value.rfind("LATEST ", 0) == 0) result.latest = value.substr(7);
        else if (value.rfind("MESSAGE ", 0) == 0) result.message = value.substr(8);
        else if (value.rfind("NOTE ", 0) == 0 && result.notes.size() < 24) result.notes.push_back(value.substr(5));
    }
    const int exit_code = pclose(pipe);
    if (exit_code != 0 && result.state != "error") result.state = "error";
    if (result.state.empty()) result.state = "error";
    if (result.state == "error" && result.message.empty()) result.message = "Update check failed";
    return result;
#else
    (void)command;
    return {"unavailable", {}, {}, "Updates run on Cardputer Zero", {}};
#endif
}
}
Result check() { return run("/usr/lib/marauder/app-updater check"); }
Result install() { return run("/usr/bin/sudo -n /usr/lib/marauder/app-updater install"); }
}
