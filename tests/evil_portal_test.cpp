// SPDX-License-Identifier: AGPL-3.0-only
#include "evil_portal.h"

#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#if defined(__linux__)
#include <net/if.h>
#include <sys/stat.h>
#endif

namespace fs = std::filesystem;
using namespace platform::evil_portal;

int main() {
#if !defined(__linux__)
    assert(supported_channel(1));
    assert(supported_channel(36));
    assert(!supported_channel(200));
    return 0;
#else
    const auto scratch = fs::temp_directory_path() /
        ("marauder-evil-portal-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto home = scratch / "home";
    const auto portal = home / "Documents" / "Marauder" / "portal";
    fs::create_directories(portal);
    const auto html = portal / "login.html";
    std::ofstream(html) << "<form method=post><input name=username></form>";
    setenv("HOME", home.c_str(), 1);

    Config config;
    config.interface = "lo";
    config.ifindex = if_nametoindex("lo");
    config.ssid = "Portal test";
    config.channel = 6;
    config.html_path = html;
    std::string error;
    assert(config.ifindex != 0);
    assert(validate_config(config, error));
    assert(supported_channel(1) && supported_channel(14));
    assert(supported_channel(36) && supported_channel(177));
    assert(!supported_channel(0) && !supported_channel(15) && !supported_channel(200));
    static_assert(kMaxCapturedFieldNameBytes == 128);
    static_assert(kMaxCapturedFieldValueBytes == 4096);

    auto invalid = config;
    invalid.interface = "../wlan0";
    assert(!validate_config(invalid, error));
    invalid = config;
    ++invalid.ifindex;
    assert(!validate_config(invalid, error));
    invalid = config;
    invalid.ssid.clear();
    assert(!validate_config(invalid, error));
    invalid.ssid.assign(33, 'x');
    assert(!validate_config(invalid, error));
    invalid = config;
    invalid.password = "short";
    assert(!validate_config(invalid, error));
    invalid.password = std::string(64, 'x');
    assert(!validate_config(invalid, error));
    invalid = config;
    invalid.channel = 15;
    assert(!validate_config(invalid, error));

    const auto outside = scratch / "outside.html";
    std::ofstream(outside) << "outside";
    invalid = config;
    invalid.html_path = outside;
    assert(!validate_config(invalid, error));
    const auto linked = portal / "linked.html";
    fs::create_symlink(html, linked);
    invalid.html_path = linked;
    assert(!validate_config(invalid, error));
    fs::remove(linked);
    fs::create_hard_link(html, linked);
    assert(!validate_config(config, error));
    fs::remove(linked);
    assert(validate_config(config, error));

    const auto helper = scratch / "fake-portal-helper";
    {
        std::ofstream output(helper);
        output << "#!/bin/sh\n"
                  "[ \"$#\" -eq 0 ] || exit 90\n"
                  "IFS= read -r request || exit 91\n"
                  "case \"$request\" in START*) ;; *) exit 92 ;; esac\n"
                  "printf 'STATUS\\tRUNNING\\t52756e6e696e67\\n'\n"
                  "printf 'CLIENTS\\t257\\n'\n"
                  "printf 'CLIENTS\\t2\\n'\n"
                  "printf 'EVENT\\t-1\\t0\\t1\\t6c6f67696e2e68746d6c\\t31302e37372e312e32\\t626164\\t706f69736f6e\\n'\n"
                  "printf 'EVENT\\t18446744073709551616\\t0\\t1\\t6c6f67696e2e68746d6c\\t31302e37372e312e32\\t626164\\t706f69736f6e\\n'\n"
                  "printf 'EVENT\\t1\\t0\\t1\\t6c6f67696e2e68746d6c\\t31302e37372e312e32\\t757365726e616d65\\t616c696365\\n'\n"
                  "IFS= read -r command || exit 93\n"
                  "[ \"$command\" = STOP ] || exit 94\n"
                  "printf 'STOPPED\\n'\n";
    }
    chmod(helper.c_str(), 0700);
    Session session({{}, helper, false});
    assert(session.start(config, error));
    bool running = false, captured = false, clients = false;
    for (unsigned attempt = 0; attempt < 100 && !captured; ++attempt) {
        for (const auto& event : session.poll()) {
            if (event.kind == EventKind::Status && event.name == "RUNNING" &&
                event.value == "Running") running = true;
            if (event.kind == EventKind::CapturedSubmission) {
                assert(event.sequence == 1 && event.html_name == "login.html" &&
                       event.client == "10.77.1.2" && event.fields.size() == 1 &&
                       event.fields[0].name == "username" && event.fields[0].value == "alice");
                captured = true;
            }
            if (event.kind == EventKind::ClientCount) {
                assert(event.connected_clients == 2);
                clients = true;
            }
        }
        if (!captured) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(running && captured && clients);
    assert(session.state() == State::Running && session.capture_count() == 1 &&
           session.connected_clients() == 2);
    session.stop();
    assert(!session.active() && session.state() == State::Stopped && session.connected_clients() == 0);

    fs::remove_all(scratch);
    return 0;
#endif
}
