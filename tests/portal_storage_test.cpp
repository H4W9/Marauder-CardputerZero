// SPDX-License-Identifier: AGPL-3.0-only
#include "portal_storage.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>

namespace {
namespace fs = std::filesystem;

std::string mount_escape(const fs::path& path) {
    std::string result;
    for (char c : path.string()) result += c == ' ' ? "\\040" : std::string(1, c);
    return result;
}

std::string contents(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void put(const fs::path& path, const std::string& value) {
    std::ofstream(path, std::ios::binary) << value;
}

} // namespace

int main() {
    using namespace platform::portal;
    const auto scratch = fs::temp_directory_path() /
        ("marauder-portal-storage-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto mount = scratch / "USB portal drive";
    const auto non_usb_mount = scratch / "internal";
    const auto fuse_mount = scratch / "USB fuse drive";
    const auto home = scratch / "home";
    const auto sys = scratch / "sys" / "class" / "block";
    const auto usb_device = scratch / "sys" / "devices" / "pci" / "usb1" / "1-1" /
                            "host0" / "target0" / "block" / "sda" / "sda1";
    const auto usb_unmounted = scratch / "sys" / "devices" / "pci" / "usb2" / "2-1" /
                               "host1" / "target1" / "block" / "sdb" / "sdb1";
    const auto usb_fuse = scratch / "sys" / "devices" / "pci" / "usb3" / "3-1" /
                          "host2" / "target2" / "block" / "sdc" / "sdc1";
    const auto internal_device = scratch / "sys" / "devices" / "pci" / "nvme" / "nvme0n1p1";
    const auto labels = scratch / "dev" / "disk" / "by-label";
    fs::create_directories(mount / "nested");
    fs::create_directories(non_usb_mount);
    fs::create_directories(fuse_mount);
    fs::create_directories(home);
    fs::create_directories(sys);
    fs::create_directories(usb_device);
    fs::create_directories(usb_unmounted);
    fs::create_directories(usb_fuse);
    fs::create_directories(internal_device);
    fs::create_directories(labels);
    put(usb_device.parent_path() / "diskseq", "101\n");
    put(usb_unmounted.parent_path() / "diskseq", "202\n");
    put(usb_fuse.parent_path() / "diskseq", "303\n");
    put(usb_device / "dev", "8:1\n");
    put(usb_device / "partition", "1\n");
    put(usb_unmounted / "dev", "8:17\n");
    put(usb_unmounted / "partition", "1\n");
    put(usb_fuse / "dev", "8:33\n");
    put(usb_fuse / "partition", "1\n");
    put(internal_device / "dev", "259:1\n");
    fs::create_symlink(usb_device, sys / "sda1");
    fs::create_symlink(usb_unmounted, sys / "sdb1");
    fs::create_symlink(usb_fuse, sys / "sdc1");
    fs::create_symlink(internal_device, sys / "nvme0n1p1");
    fs::create_symlink("../../sda1", labels / "PORTALS");
    fs::create_symlink("../../sdb1", labels / "IMPORT");
    fs::create_symlink("../../sdc1", labels / "FUSEPORTAL");

    const auto mountinfo = scratch / "mountinfo";
    std::ofstream mounts(mountinfo);
    mounts << "20 1 8:1 / / rw,relatime - ext4 /dev/sda1 rw\n";
    mounts << "21 1 8:1 / " << mount_escape(mount)
           << " ro,nosuid,nodev - vfat /dev/sda1 ro\n";
    mounts << "22 1 259:1 / " << mount_escape(non_usb_mount)
           << " rw - ext4 /dev/nvme0n1p1 rw\n";
    mounts << "24 1 0:55 / " << mount_escape(fuse_mount)
           << " rw,nosuid,nodev - fuseblk /dev/sdc1 rw\n";
    mounts << "23 1 8:1 / " << mount_escape(scratch / "missing")
           << " rw - vfat /dev/sda1 rw\n";
    mounts.close();

    Paths paths;
    paths.mountinfo = mountinfo;
    paths.sys_class_block = sys;
    paths.dev_disk_by_label = labels;
    paths.home = home;

    const auto detected = usb_mounts(paths);
    assert(detected.size() == 2);
    const auto portal_drive = std::find_if(detected.begin(), detected.end(), [](const auto& item) {
        return item.interface == "/dev/sda1";
    });
    const auto fuse_drive = std::find_if(detected.begin(), detected.end(), [](const auto& item) {
        return item.interface == "/dev/sdc1";
    });
    assert(portal_drive != detected.end() && portal_drive->label == "PORTALS");
    assert(portal_drive->disk_sequence == "101");
    assert(portal_drive->mount_path == mount && portal_drive->read_only);
    assert(fuse_drive != detected.end() && fuse_drive->label == "FUSEPORTAL");
    assert(fuse_drive->mount_path == fuse_mount);
    const auto available = usb_devices(paths);
    assert(available.size() == 3);
    const auto unmounted = std::find_if(available.begin(), available.end(), [](const auto& item) {
        return item.interface == "/dev/sdb1";
    });
    assert(unmounted != available.end() && unmounted->label == "IMPORT" && unmounted->mount_path.empty());
    assert(unmounted->disk_sequence == "202");

    put(mount / "index.HTML", "first portal");
    put(mount / "login.HtM", "login");
    put(mount / "notes.txt", "ignored");
    put(mount / "nested" / "hidden.html", "nested");
    fs::create_symlink(mount / "index.HTML", mount / "linked.html");
    auto media_files = list_mount_html(*portal_drive);
    assert(media_files.size() == 2);
    assert(media_files[0].name == "index.HTML" && media_files[0].bytes == 12);
    assert(media_files[0].modified > 0);
    assert(media_files[1].name == "login.HtM");

    for (std::size_t i = 0; i < kMaxListedFiles + 8; ++i)
        put(mount / ("bulk-" + std::to_string(i) + ".html"), "x");
    assert(list_mount_html(*portal_drive).size() == kMaxListedFiles);

    assert(local_directory(paths) == home / "Documents" / "Marauder" / "portal");
    auto imported = import_html(*portal_drive, "index.HTML", 0, paths);
    assert(imported.ok);
    const auto local = local_directory(paths) / "index.HTML";
    assert(contents(local) == "first portal");
    put(mount / "index.HTML", "replacement portal");
    assert(import_html(*portal_drive, "index.HTML", 0, paths).ok);
    assert(contents(local) == "replacement portal");
    const auto original_mountinfo = contents(mountinfo);
    auto replaced_mountinfo = original_mountinfo;
    const auto identity = replaced_mountinfo.find("21 1 8:1");
    assert(identity != std::string::npos);
    replaced_mountinfo.replace(identity, std::string("21 1 8:1").size(), "91 1 8:1");
    put(mountinfo, replaced_mountinfo);
    assert(!import_html(*portal_drive, "index.HTML", 0, paths).ok);
    put(mountinfo, original_mountinfo);
    auto local_files = list_local_html(paths);
    assert(local_files.size() == 1 && local_files[0].name == "index.HTML");

    assert(!import_html(*portal_drive, "../index.HTML", 0, paths).ok);
    assert(!import_html(*portal_drive, "index.HTML", std::numeric_limits<std::uint64_t>::max(), paths).ok);
    std::atomic<bool> cancelled{true};
    assert(!import_html(*portal_drive, "index.HTML", 0, paths, &cancelled).ok);
    fs::create_symlink(mount / "index.HTML", mount / "source-link.html");
    assert(!import_html(*portal_drive, "source-link.html", 0, paths).ok);

    const auto oversized = mount / "oversized.html";
    put(oversized, "x");
    fs::resize_file(oversized, kMaxImportBytes + 1);
    assert(!import_html(*portal_drive, "oversized.html", 0, paths).ok);

    const auto outside = scratch / "outside.html";
    put(outside, "outside-safe");
    put(mount / "bad.html", "malicious replacement");
    fs::create_symlink(outside, local_directory(paths) / "bad.html");
    assert(!import_html(*portal_drive, "bad.html", 0, paths).ok);
    assert(contents(outside) == "outside-safe");
    assert(!delete_local_html("bad.html", paths).ok);
    assert(fs::is_symlink(local_directory(paths) / "bad.html"));

    assert(!delete_local_html("../index.HTML", paths).ok);
    assert(delete_local_html("index.HTML", paths).ok);
    assert(!fs::exists(local));

    const auto unsafe_home = scratch / "unsafe-home";
    fs::create_directories(unsafe_home);
    fs::create_symlink(home / "Documents", unsafe_home / "Documents");
    Paths unsafe_paths = paths;
    unsafe_paths.home = unsafe_home;
    assert(!import_html(*portal_drive, "login.HtM", 0, unsafe_paths).ok);

    fs::remove_all(scratch);
}
