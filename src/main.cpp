/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"
#include "portal_storage.h"

#include <string>

int main(int argc, char** argv) {
    if (argc > 1 && (std::string(argv[1]).rfind("--portal-", 0) == 0 ||
                     std::string(argv[1]) == "--pcap-export-helper"))
        return platform::portal::portal_helper_main(argc, argv);
    app::Application application;
    return application.run();
}
