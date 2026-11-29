// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace platform::portal {

// Bounds keep removable-media enumeration and imports predictable on the device.
constexpr std::size_t kMaxListedFiles = 256;
constexpr std::uint64_t kMaxImportBytes = 16ULL * 1024ULL * 1024ULL;

struct Paths {
    std::filesystem::path mountinfo{"/proc/self/mountinfo"};
    std::filesystem::path sys_class_block{"/sys/class/block"};
    std::filesystem::path dev_disk_by_label{"/dev/disk/by-label"};
    std::filesystem::path dev_root{"/dev"};
    std::filesystem::path udisksctl{"/usr/bin/udisksctl"};
    std::filesystem::path home;
};

struct UsbMount {
    std::string label;
    std::string interface;
    std::filesystem::path mount_path;
    bool read_only{};
    std::string mount_id;
    std::string device_id;
    std::string disk_sequence;
};

struct HtmlFile {
    std::string name;
    std::uint64_t bytes{};
    std::int64_t modified{}; // Seconds since the Unix epoch.
};

struct Result {
    bool ok{};
    std::string message;
};

struct HtmlListResult {
    bool ok{};
    std::string message;
    std::vector<HtmlFile> files;
};

std::vector<UsbMount> usb_mounts(const Paths& paths = {});
std::vector<UsbMount> usb_devices(const Paths& paths = {});
Result mount_usb(UsbMount& device, const Paths& paths = {});
std::vector<HtmlFile> list_mount_html(const UsbMount& mount);
HtmlListResult list_mount_html_isolated(const UsbMount& mount, unsigned timeout_seconds = 15);
std::filesystem::path local_directory(const Paths& paths = {});
std::vector<HtmlFile> list_local_html(const Paths& paths = {});

// reserve_bytes must remain available after the import completes.
Result import_html(const UsbMount& mount, const std::string& name,
                   std::uint64_t reserve_bytes, const Paths& paths = {},
                   const std::atomic<bool>* cancel = nullptr);
Result import_html_isolated(const UsbMount& mount, const std::string& name,
                            std::uint64_t reserve_bytes, const std::atomic<bool>* cancel = nullptr,
                            unsigned timeout_seconds = 60);
int portal_helper_main(int argc, char** argv);
Result delete_local_html(const std::string& name, const Paths& paths = {});

} // namespace platform::portal
