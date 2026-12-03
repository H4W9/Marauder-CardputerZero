// SPDX-License-Identifier: AGPL-3.0-only
#include "portal_storage.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <limits>
#include <string>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>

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

int main(int argc, char** argv) {
    using namespace platform::portal;
    if (argc > 1 && (std::string(argv[1]).rfind("--portal-", 0) == 0 ||
                     std::string(argv[1]) == "--pcap-export-helper"))
        return portal_helper_main(argc, argv);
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
    struct stat mount_status {};
    assert(::stat(mount.c_str(), &mount_status) == 0);
    const auto mount_device = std::to_string(::major(mount_status.st_dev)) + ":" +
                              std::to_string(::minor(mount_status.st_dev));
    const std::string internal_device_id = mount_device == "259:1" ? "259:2" : "259:1";
    put(usb_device.parent_path() / "diskseq", "101\n");
    put(usb_unmounted.parent_path() / "diskseq", "202\n");
    put(usb_fuse.parent_path() / "diskseq", "303\n");
    put(usb_device / "dev", mount_device + "\n");
    put(usb_device / "partition", "1\n");
    put(usb_unmounted / "dev", "8:17\n");
    put(usb_unmounted / "partition", "1\n");
    put(usb_fuse / "dev", "8:33\n");
    put(usb_fuse / "partition", "1\n");
    put(internal_device / "dev", internal_device_id + "\n");
    fs::create_symlink(usb_device, sys / "sda1");
    fs::create_symlink(usb_unmounted, sys / "sdb1");
    fs::create_symlink(usb_fuse, sys / "sdc1");
    fs::create_symlink(internal_device, sys / "nvme0n1p1");
    fs::create_symlink("../../sda1", labels / "PORTALS");
    fs::create_symlink("../../sdb1", labels / "IMPORT");
    fs::create_symlink("../../sdc1", labels / "FUSEPORTAL");

    const auto mountinfo = scratch / "mountinfo";
    std::ofstream mounts(mountinfo);
    mounts << "20 1 " << mount_device << " / / rw,relatime - ext4 /dev/sda1 rw\n";
    mounts << "21 1 " << mount_device << " / " << mount_escape(mount)
           << " ro,nosuid,nodev - vfat /dev/sda1 ro\n";
    mounts << "22 1 " << internal_device_id << " / " << mount_escape(non_usb_mount)
           << " rw - ext4 /dev/nvme0n1p1 rw\n";
    mounts << "24 1 0:55 / " << mount_escape(fuse_mount)
           << " rw,nosuid,nodev - fuseblk /dev/sdc1 rw\n";
    mounts << "23 1 " << mount_device << " / " << mount_escape(scratch / "missing")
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
    const auto original_identity = "21 1 " + mount_device;
    const auto replacement_identity = "91 1 " + mount_device;
    const auto identity = replaced_mountinfo.find(original_identity);
    assert(identity != std::string::npos);
    replaced_mountinfo.replace(identity, original_identity.size(), replacement_identity);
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

    // Credential imports accept only exact root files with one printable line.
    const auto config = home / ".config" / "marauder-cardputerzero";
    put(mount / "wigle_api_name", "account-name");
    put(mount / "wigle_token_key", "token-value\n");
    put(mount / "wdg_wars_api_key", "wdg-value\r\n");
    auto inspected = inspect_credentials(*portal_drive, paths);
    assert(inspected.ok && inspected.found_mask == kAllCredentialFields);
    for (const auto& field : inspected.fields) assert(field.found);
    auto isolated_inspection = inspect_credentials_isolated(*portal_drive, paths, 5);
    assert(isolated_inspection.ok && isolated_inspection.found_mask == kAllCredentialFields);
    auto credentials = import_credentials(*portal_drive, paths);
    assert(credentials.ok && credentials.found == 3 && credentials.imported == 3);
    assert(credentials.message.find("account-name") == std::string::npos);
    assert(credentials.message.find("token-value") == std::string::npos);
    assert(contents(config / "wigle-api-name") == "account-name");
    assert(contents(config / "wigle-api-token") == "token-value");
    assert(contents(config / "wdgwars-api-key") == "wdg-value");
    auto isolated = import_credentials_isolated(*portal_drive, paths, kAllCredentialFields, 5);
    assert(isolated.ok && isolated.found == 3 && isolated.imported == 3);
    assert(isolated.message.find("account-name") == std::string::npos);
    assert(isolated.message.find("token-value") == std::string::npos);
    struct stat credential_status {}, directory_status {};
    assert(::stat((config / "wigle-api-name").c_str(), &credential_status) == 0);
    assert((credential_status.st_mode & 0777) == 0600);
    assert(::stat(config.c_str(), &directory_status) == 0);
    assert((directory_status.st_mode & 0777) == 0700);

    // Every commit boundary rolls all credentials back, including directory sync failure.
    put(mount / "wigle_api_name", "transaction-new-name");
    put(mount / "wigle_token_key", "transaction-new-token");
    put(mount / "wdg_wars_api_key", "transaction-new-wdg");
    const char* destinations[] = {"wigle-api-name", "wigle-api-token", "wdgwars-api-key"};
    const char* old_values[] = {"account-name", "token-value", "wdg-value"};
    const auto assert_transaction_old = [&] {
        assert(contents(config / "wigle-api-name") == "account-name");
        assert(contents(config / "wigle-api-token") == "token-value");
        assert(contents(config / "wdgwars-api-key") == "wdg-value");
        for (const char* name : {"wigle-api-name", "wigle-api-token", "wdgwars-api-key"}) {
            struct stat status {};
            assert(::stat((config / name).c_str(), &status) == 0);
            assert((status.st_mode & 0777) == 0600);
        }
        assert(!fs::exists(config / ".credential-import-journal"));
        for (const auto& item : fs::directory_iterator(config)) {
            const auto name = item.path().filename().string();
            assert(name == ".credential-import-lock" || name.rfind(".credential-import-", 0) != 0);
        }
        struct stat lock_status {};
        assert(::lstat((config / ".credential-import-lock").c_str(), &lock_status) == 0);
        assert(S_ISREG(lock_status.st_mode) && (lock_status.st_mode & 0777) == 0600);
    };
    for (const char* step : {"1", "2", "3"}) {
        assert(::setenv("MARAUDER_TEST_CREDENTIAL_FAIL_AFTER_RENAME", step, 1) == 0);
        assert(!import_credentials(*portal_drive, paths).ok);
        assert(::unsetenv("MARAUDER_TEST_CREDENTIAL_FAIL_AFTER_RENAME") == 0);
        assert_transaction_old();
    }
    assert(::setenv("MARAUDER_TEST_CREDENTIAL_FAIL_DIRECTORY_FSYNC", "1", 1) == 0);
    assert(!import_credentials(*portal_drive, paths).ok);
    assert(::unsetenv("MARAUDER_TEST_CREDENTIAL_FAIL_DIRECTORY_FSYNC") == 0);
    assert_transaction_old();

    // A timed-out helper is killed, reaped, and recovered from its journal.
    assert(::setenv("MARAUDER_TEST_CREDENTIAL_PAUSE_AFTER_RENAME", "1", 1) == 0);
    const auto timed_out = import_credentials_isolated(*portal_drive, paths, kAllCredentialFields, 1);
    assert(!timed_out.ok && timed_out.message.find("timed out") != std::string::npos);
    assert(::unsetenv("MARAUDER_TEST_CREDENTIAL_PAUSE_AFTER_RENAME") == 0);
    assert_transaction_old();

    // Concurrent imports serialize: a contender neither recovers nor deletes the active transaction.
    const pid_t concurrent_child = ::fork();
    assert(concurrent_child >= 0);
    if (concurrent_child == 0) {
        ::setenv("MARAUDER_TEST_CREDENTIAL_PAUSE_AFTER_RENAME", "1", 1);
        const auto result = import_credentials(*portal_drive, paths);
        _exit(result.ok ? 0 : 2);
    }
    bool journal_visible = false;
    for (unsigned attempt = 0; attempt < 300; ++attempt) {
        if (fs::exists(config / ".credential-import-journal")) { journal_visible = true; break; }
        ::usleep(10000);
    }
    assert(journal_visible);
    const auto contention_started = std::chrono::steady_clock::now();
    const auto contended = import_credentials(*portal_drive, paths);
    const auto contention_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - contention_started).count();
    assert(!contended.ok && contention_ms >= 1500 && contention_ms < 5000);
    assert(fs::exists(config / ".credential-import-journal"));
    assert(contents(config / "wigle-api-name") == "transaction-new-name");
    assert(::kill(concurrent_child, SIGKILL) == 0);
    int concurrent_status{};
    while (::waitpid(concurrent_child, &concurrent_status, 0) < 0 && errno == EINTR) {}
    assert(import_credentials(*portal_drive, paths).ok);
    assert(contents(config / "wigle-api-name") == "transaction-new-name");
    assert(contents(config / "wigle-api-token") == "transaction-new-token");
    assert(contents(config / "wdgwars-api-key") == "transaction-new-wdg");
    for (std::size_t i = 0; i < 3; ++i) {
        put(config / destinations[i], old_values[i]);
        ::chmod((config / destinations[i]).c_str(), 0600);
    }
    assert_transaction_old();

    // The lock itself must be a private regular file; symlinks and directories are rejected.
    fs::remove(config / ".credential-import-lock");
    const auto outside_lock = scratch / "outside-lock";
    put(outside_lock, "outside-safe");
    fs::create_symlink(outside_lock, config / ".credential-import-lock");
    assert(!import_credentials(*portal_drive, paths).ok);
    assert(contents(outside_lock) == "outside-safe");
    fs::remove(config / ".credential-import-lock");
    fs::create_directory(config / ".credential-import-lock");
    assert(!import_credentials(*portal_drive, paths).ok);
    fs::remove(config / ".credential-import-lock");

    // A destination that did not exist before the transaction is removed on rollback.
    fs::remove(config / "wdgwars-api-key");
    assert(::setenv("MARAUDER_TEST_CREDENTIAL_FAIL_AFTER_RENAME", "3", 1) == 0);
    assert(!import_credentials(*portal_drive, paths).ok);
    assert(::unsetenv("MARAUDER_TEST_CREDENTIAL_FAIL_AFTER_RENAME") == 0);
    assert(contents(config / "wigle-api-name") == "account-name");
    assert(contents(config / "wigle-api-token") == "token-value");
    assert(!fs::exists(config / "wdgwars-api-key"));
    put(config / "wdgwars-api-key", "wdg-value");
    ::chmod((config / "wdgwars-api-key").c_str(), 0600);

    // A journal left by a killed helper is rolled back before source validation.
    std::string journal;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto temporary = ".credential-import-999-1-new-" + std::to_string(i);
        const auto backup = ".credential-import-999-1-old-" + std::to_string(i);
        put(config / temporary, "staged-secret");
        put(config / backup, old_values[i]);
        ::chmod((config / temporary).c_str(), 0600);
        ::chmod((config / backup).c_str(), 0600);
        journal += std::string(destinations[i]) + " " + temporary + " " + backup + " 1\n";
    }
    put(config / "wigle-api-name", "partially-committed");
    ::chmod((config / "wigle-api-name").c_str(), 0600);
    put(config / ".credential-import-journal", journal);
    ::chmod((config / ".credential-import-journal").c_str(), 0600);
    put(mount / "wigle_token_key", "invalid source with spaces");
    assert(!import_credentials(*portal_drive, paths).ok);
    assert_transaction_old();

    // Journal fields cannot escape the credential directory.
    const auto traversal_target = scratch / "journal-traversal-target";
    put(traversal_target, "outside-safe");
    put(config / ".credential-import-journal",
        "wigle-api-name ../journal-traversal-target .credential-import-1-1-old-0 1\n");
    ::chmod((config / ".credential-import-journal").c_str(), 0600);
    assert(!import_credentials(*portal_drive, paths).ok);
    assert(contents(traversal_target) == "outside-safe");
    fs::remove(config / ".credential-import-journal");

    // Selection imports only the marked credential and preserves the others.
    put(mount / "wigle_api_name", "selected-name");
    put(mount / "wigle_token_key", "unselected-token");
    credentials = import_credentials(*portal_drive, paths, kCredentialWigleApiName);
    assert(credentials.ok && credentials.found == 1 && credentials.imported == 1);
    assert(contents(config / "wigle-api-name") == "selected-name");
    assert(contents(config / "wigle-api-token") == "token-value");

    // Missing files preserve existing values while present files are replaced.
    fs::remove(mount / "wigle_token_key");
    put(mount / "wigle_api_name", "updated-name");
    fs::remove(mount / "wdg_wars_api_key");
    credentials = import_credentials(*portal_drive, paths);
    assert(credentials.ok && credentials.imported == 1);
    assert(contents(config / "wigle-api-name") == "updated-name");
    assert(contents(config / "wigle-api-token") == "token-value");
    assert(contents(config / "wdgwars-api-key") == "wdg-value");

    // Invalid input is rejected before any of the present files are installed.
    put(mount / "wigle_api_name", "must-not-install");
    put(mount / "wigle_token_key", "two\nlines");
    credentials = import_credentials(*portal_drive, paths);
    assert(!credentials.ok && contents(config / "wigle-api-name") == "updated-name");
    assert(credentials.message.find("two") == std::string::npos);
    put(mount / "wigle_token_key", "");
    assert(!import_credentials(*portal_drive, paths).ok);
    put(mount / "wigle_token_key", "lone-cr\r");
    assert(!import_credentials(*portal_drive, paths).ok);
    put(mount / "wigle_token_key", std::string(513, 'x'));
    assert(!import_credentials(*portal_drive, paths).ok);
    put(mount / "wigle_token_key", std::string(512, 'x') + "\r\n");
    assert(import_credentials(*portal_drive, paths).ok);
    assert(contents(config / "wigle-api-token").size() == 512);
    put(mount / "wigle_token_key", "has space");
    assert(!import_credentials(*portal_drive, paths).ok);
    put(mount / "wigle_token_key", std::string("bad") + char(0x7f));
    assert(!import_credentials(*portal_drive, paths).ok);

    fs::remove(mount / "wigle_token_key");
    fs::create_symlink(mount / "wigle_api_name", mount / "wigle_token_key");
    assert(!import_credentials(*portal_drive, paths).ok);
    fs::remove(mount / "wigle_token_key");
    fs::create_directory(mount / "wigle_token_key");
    assert(!import_credentials(*portal_drive, paths).ok);
    fs::remove(mount / "wigle_token_key");
    fs::remove(mount / "wigle_api_name");

    // No exact root files is a successful no-op, including similarly named subdirectory files.
    fs::create_directories(mount / "credentials");
    put(mount / "credentials" / "wigle_api_name", "nested-value");
    credentials = import_credentials(*portal_drive, paths);
    assert(credentials.ok && credentials.found == 0 && credentials.imported == 0);
    assert(contents(config / "wigle-api-name") == "must-not-install");

    // Destination symlinks and stale/hot-swapped mount identity are rejected.
    const auto outside_credential = scratch / "outside-credential";
    put(outside_credential, "outside-safe");
    fs::remove(config / "wigle-api-name");
    fs::create_symlink(outside_credential, config / "wigle-api-name");
    put(mount / "wigle_api_name", "replacement");
    assert(!import_credentials(*portal_drive, paths).ok);
    assert(contents(outside_credential) == "outside-safe");
    fs::remove(config / "wigle-api-name");
    put(config / "wigle-api-name", "restored");
    ::chmod((config / "wigle-api-name").c_str(), 0644);
    assert(import_credentials(*portal_drive, paths).ok);
    assert(::stat((config / "wigle-api-name").c_str(), &credential_status) == 0);
    assert((credential_status.st_mode & 0777) == 0600);
    put(mountinfo, replaced_mountinfo);
    assert(!import_credentials(*portal_drive, paths).ok);
    put(mountinfo, original_mountinfo);
    auto stale_mount = *portal_drive;
    stale_mount.disk_sequence = "changed";
    assert(!import_credentials(stale_mount, paths).ok);

    // PCAP export uses the same pinned removable-media identity and writes only
    // to USB/Marauder/pcap, replacing an existing regular file atomically.
    auto writable_mountinfo = original_mountinfo;
    const std::string read_only_options = " ro,nosuid,nodev - vfat /dev/sda1 ro";
    const auto read_only_at = writable_mountinfo.find(read_only_options);
    assert(read_only_at != std::string::npos);
    writable_mountinfo.replace(read_only_at, read_only_options.size(),
                               " rw,nosuid,nodev - vfat /dev/sda1 rw");
    put(mountinfo, writable_mountinfo);
    const auto writable_mounts = usb_mounts(paths);
    const auto writable_drive = std::find_if(writable_mounts.begin(), writable_mounts.end(), [](const auto& item) {
        return item.interface == "/dev/sda1";
    });
    assert(writable_drive != writable_mounts.end() && !writable_drive->read_only);

    // Evil-portal captures are listed by their exact app-owned naming policy,
    // parsed into bounded field/value pairs, and never follow links.
    const auto credential_captures = credential_capture_directory(paths);
    assert(credential_captures == home / "Documents" / "Marauder" / "credentials");
    fs::create_directories(credential_captures);
    const std::string capture_name = "evil-portal-20261201T235800Z-123.jsonl";
    const std::string capture_payload =
        "{\"timestamp\":\"2026-12-01T23:58:01+00:00\",\"client\":\"10.77.1.2\","
        "\"html\":\"login.html\",\"fields\":{\"user\":[\"alice\"],"
        "\"password\":[\"pa\\nss\",\"\\u2603\"]}}\n";
    put(credential_captures / capture_name, capture_payload);
    put(credential_captures / "evil-portal-.jsonl", capture_payload);
    put(credential_captures / "evil-portal-wrong.JSONL", capture_payload);
    put(credential_captures / "other.jsonl", capture_payload);
    const auto outside_capture = scratch / "outside-capture";
    put(outside_capture, capture_payload);
    fs::create_symlink(outside_capture,
                       credential_captures / "evil-portal-symlink.jsonl");
    fs::create_hard_link(outside_capture,
                         credential_captures / "evil-portal-hardlink.jsonl");

    auto capture_files = list_credential_captures(paths);
    assert(capture_files.ok && capture_files.files.size() == 1);
    assert(capture_files.files[0].name == capture_name);
    assert(capture_files.files[0].bytes == capture_payload.size());
    assert(capture_files.files[0].modified > 0);
    for (unsigned index = 0; index <= kMaxListedFiles; ++index) {
        char suffix[16];
        std::snprintf(suffix, sizeof(suffix), "z%03u", index);
        put(credential_captures / (std::string("evil-portal-") + suffix + ".jsonl"), capture_payload);
    }
    const auto capped_files = list_credential_captures(paths);
    assert(capped_files.ok && capped_files.files.size() == kMaxListedFiles);
    assert(capped_files.message == "Showing the first 256 credential captures");
    assert(capped_files.files.front().name == capture_name);
    assert(capped_files.files.back().name == "evil-portal-z254.jsonl");
    for (unsigned index = 0; index <= kMaxListedFiles; ++index) {
        char suffix[16];
        std::snprintf(suffix, sizeof(suffix), "z%03u", index);
        fs::remove(credential_captures / (std::string("evil-portal-") + suffix + ".jsonl"));
    }
    auto capture_entries = read_credential_capture(capture_name, paths);
    assert(capture_entries.ok && !capture_entries.truncated && capture_entries.entries.size() == 1);
    assert(capture_entries.entries[0].timestamp == "2026-12-01T23:58:01+00:00");
    assert(capture_entries.entries[0].client == "10.77.1.2");
    assert(capture_entries.entries[0].html_name == "login.html");
    assert(capture_entries.entries[0].fields.size() == 3);
    assert(capture_entries.entries[0].fields[0].name == "user" &&
           capture_entries.entries[0].fields[0].value == "alice");
    assert(capture_entries.entries[0].fields[1].name == "password" &&
           capture_entries.entries[0].fields[1].value == "pa\nss");
    assert(capture_entries.entries[0].fields[2].value == "\xe2\x98\x83");
    std::atomic<bool> cancel_credentials{true};
    const auto cancelled_read = read_credential_capture(capture_name, paths, &cancel_credentials);
    assert(!cancelled_read.ok && cancelled_read.message == "Credential capture read cancelled");
    assert(!read_credential_capture("../" + capture_name, paths).ok);
    assert(!read_credential_capture("evil-portal-symlink.jsonl", paths).ok);
    assert(!read_credential_capture("evil-portal-hardlink.jsonl", paths).ok);

    const auto malformed_capture = "evil-portal-malformed.jsonl";
    put(credential_captures / malformed_capture,
        "{\"timestamp\":\"x\",\"client\":\"y\",\"fields\":{\"a\":[1]}}\n");
    assert(!read_credential_capture(malformed_capture, paths).ok);
    put(credential_captures / malformed_capture,
        "{\"timestamp\":\"x\",\"client\":\"y\",\"fields\":{\"a\":[\"b\"]}}");
    assert(!read_credential_capture(malformed_capture, paths).ok);
    fs::remove(credential_captures / malformed_capture);

    const auto bounded_capture = "evil-portal-bounded.jsonl";
    std::string bounded_payload;
    const std::string bounded_line =
        "{\"timestamp\":\"x\",\"client\":\"y\",\"fields\":{\"a\":[\"b\"]}}\n";
    for (std::size_t i = 0; i < kMaxCredentialCaptureEntries + 1; ++i)
        bounded_payload += bounded_line;
    put(credential_captures / bounded_capture, bounded_payload);
    auto bounded_entries = read_credential_capture(bounded_capture, paths);
    assert(bounded_entries.ok && bounded_entries.truncated);
    assert(bounded_entries.entries.size() == kMaxCredentialCaptureEntries);
    assert(delete_credential_capture(bounded_capture, paths).ok);
    assert(!fs::exists(credential_captures / bounded_capture));
    assert(!delete_credential_capture("evil-portal-symlink.jsonl", paths).ok);
    assert(!delete_credential_capture("evil-portal-hardlink.jsonl", paths).ok);
    assert(!delete_credential_capture("../" + capture_name, paths).ok);

    // Credential exports use the descriptor-pinned USB identity and an atomic
    // staged rename into USB/Marauder/credentials.
    assert(!export_credential_capture(*portal_drive, capture_name, paths).ok);
    const auto cancelled_credential_export = export_credential_capture(
        *writable_drive, capture_name, paths, &cancel_credentials);
    assert(!cancelled_credential_export.ok &&
           cancelled_credential_export.message == "Credential export cancelled");
    assert(export_credential_capture(*writable_drive, capture_name, paths).ok);
    const auto exported_capture = mount / "Marauder" / "credentials" / capture_name;
    assert(contents(exported_capture) == capture_payload);
    put(exported_capture, "old-capture");
    assert(export_credential_capture(*writable_drive, capture_name, paths).ok);
    assert(contents(exported_capture) == capture_payload);
    const auto outside_usb_capture = scratch / "outside-usb-capture";
    put(outside_usb_capture, "outside-safe");
    fs::remove(exported_capture);
    fs::create_symlink(outside_usb_capture, exported_capture);
    assert(!export_credential_capture(*writable_drive, capture_name, paths).ok);
    assert(contents(outside_usb_capture) == "outside-safe");
    fs::remove(exported_capture);
    auto stale_credential_mount = *writable_drive;
    stale_credential_mount.disk_sequence = "stale";
    assert(!export_credential_capture(stale_credential_mount, capture_name, paths).ok);
    assert(!export_credential_capture(*writable_drive, "../" + capture_name, paths).ok);
    for (const auto& entry : fs::directory_iterator(mount / "Marauder" / "credentials"))
        assert(entry.path().filename().string().rfind(".credential-export-", 0) != 0);
    assert(delete_credential_capture(capture_name, paths).ok);
    assert(!fs::exists(credential_captures / capture_name));

    const auto captures = scratch / "captures";
    fs::create_directory(captures);
    put(captures / "capture.pcap", "pcap-one");
    assert(!export_pcap(*writable_drive, captures, "../capture.pcap", false, paths).ok);
    assert(!export_pcap(*writable_drive, captures, "capture.pcap", true, paths).ok);
    assert(export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);
    const auto exported = mount / "Marauder" / "pcap" / "capture.pcap";
    assert(contents(exported) == "pcap-one");
    const auto isolated_skip = export_pcap_isolated(*writable_drive, captures, "capture.pcap",
                                                    false, paths, nullptr, 5, PcapConflict::Skip);
    assert(isolated_skip.ok && isolated_skip.message.rfind("Skipped", 0) == 0);
    put(captures / "capture.pcap", "pcap-two");
    const auto skipped = export_pcap(*writable_drive, captures, "capture.pcap", false, paths,
                                     nullptr, -1, PcapConflict::Skip);
    assert(skipped.ok && skipped.message.rfind("Skipped", 0) == 0);
    assert(contents(exported) == "pcap-one");
    const auto renamed = export_pcap(*writable_drive, captures, "capture.pcap", false, paths,
                                     nullptr, -1, PcapConflict::Rename);
    assert(renamed.ok && contents(mount / "Marauder" / "pcap" / "capture_1.pcap") == "pcap-two");
    assert(contents(exported) == "pcap-one");
    assert(export_pcap(*writable_drive, captures, "capture.pcap", false, paths,
                       nullptr, -1, PcapConflict::Rename).ok);
    assert(contents(mount / "Marauder" / "pcap" / "capture_2.pcap") == "pcap-two");
    std::atomic<std::uint64_t> copied_bytes{0};
    const auto isolated_rename = export_pcap_isolated(*writable_drive, captures, "capture.pcap",
        false, paths, nullptr, 5, PcapConflict::Rename, &copied_bytes);
    assert(isolated_rename.ok && copied_bytes.load() == 8);
    assert(contents(mount / "Marauder" / "pcap" / "capture_3.pcap") == "pcap-two");

    // A path replacement after the mount was opened cannot redirect writes:
    // all work remains relative to the validated mount dirfd.
    assert(::setenv("MARAUDER_TEST_PCAP_PAUSE_AFTER_MOUNT_OPEN", "1", 1) == 0);
    put(captures / "capture.pcap", "fd-pinned");
    auto fd_pinned_export = std::async(std::launch::async, [&] {
        return export_pcap(*writable_drive, captures, "capture.pcap", false, paths);
    });
    ::usleep(100000);
    const auto original_mount = scratch / "original-mount";
    fs::rename(mount, original_mount);
    fs::create_directory(mount);
    assert(fd_pinned_export.get().ok);
    assert(contents(original_mount / "Marauder" / "pcap" / "capture.pcap") == "fd-pinned");
    assert(!fs::exists(mount / "Marauder"));
    fs::remove(mount);
    fs::rename(original_mount, mount);
    assert(::unsetenv("MARAUDER_TEST_PCAP_PAUSE_AFTER_MOUNT_OPEN") == 0);
    put(captures / "capture.pcap", "pcap-replacement");
    assert(export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);
    assert(contents(exported) == "pcap-replacement");

    fs::create_symlink(captures / "capture.pcap", captures / "linked.pcap");
    assert(!export_pcap(*writable_drive, captures, "linked.pcap", false, paths).ok);
    fs::create_hard_link(captures / "capture.pcap", captures / "hardlinked.pcap");
    assert(!export_pcap(*writable_drive, captures, "hardlinked.pcap", false, paths).ok);
    fs::remove(captures / "hardlinked.pcap");
    fs::create_directory(captures / "directory.pcap");
    assert(!export_pcap(*writable_drive, captures, "directory.pcap", false, paths).ok);
    const auto outside_export = scratch / "outside-export";
    put(outside_export, "outside-safe");
    fs::remove(exported);
    fs::create_symlink(outside_export, exported);
    assert(!export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);
    assert(contents(outside_export) == "outside-safe");
    fs::remove(exported);
    fs::create_directory(exported);
    assert(!export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);
    fs::remove(exported);
    fs::remove_all(mount / "Marauder");
    const auto outside_directory = scratch / "outside-directory";
    fs::create_directory(outside_directory);
    fs::create_symlink(outside_directory, mount / "Marauder");
    assert(!export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);
    fs::remove(mount / "Marauder");
    assert(export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);

    // Both newly-created directory entries require a successful parent fsync.
    fs::remove_all(mount / "Marauder");
    assert(::setenv("MARAUDER_TEST_PCAP_FAIL_PARENT_FSYNC", "Marauder", 1) == 0);
    assert(!export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);
    assert(::unsetenv("MARAUDER_TEST_PCAP_FAIL_PARENT_FSYNC") == 0);
    fs::remove_all(mount / "Marauder");
    fs::create_directory(mount / "Marauder");
    assert(::setenv("MARAUDER_TEST_PCAP_FAIL_PARENT_FSYNC", "pcap", 1) == 0);
    assert(!export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);
    assert(::unsetenv("MARAUDER_TEST_PCAP_FAIL_PARENT_FSYNC") == 0);
    fs::remove_all(mount / "Marauder");
    assert(export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);

    put(mountinfo, original_mountinfo);
    assert(!export_pcap(*portal_drive, captures, "capture.pcap", false, paths).ok);
    put(mountinfo, replaced_mountinfo);
    assert(!export_pcap(*writable_drive, captures, "capture.pcap", false, paths).ok);
    put(mountinfo, writable_mountinfo);

    struct statvfs usb_space {};
    assert(::statvfs(mount.c_str(), &usb_space) == 0);
    const auto available_bytes = static_cast<std::uint64_t>(usb_space.f_bavail) * usb_space.f_frsize;
    const auto oversized_pcap = captures / "oversized.pcap";
    std::error_code resize_error;
    fs::resize_file(oversized_pcap, available_bytes + 1, resize_error);
    if (!resize_error) assert(!export_pcap(*writable_drive, captures, "oversized.pcap", false, paths).ok);
    fs::remove(oversized_pcap);

    assert(::setenv("MARAUDER_TEST_PCAP_PAUSE_AFTER_COPY", "1", 1) == 0);
    put(captures / "capture.pcap", "stable-source");
    auto source_swap = std::async(std::launch::async, [&] {
        return export_pcap(*writable_drive, captures, "capture.pcap", false, paths);
    });
    ::usleep(100000);
    put(captures / "capture.pcap", "changed-source");
    assert(!source_swap.get().ok);

    put(captures / "capture.pcap", "stable-source");
    auto mount_swap = std::async(std::launch::async, [&] {
        return export_pcap(*writable_drive, captures, "capture.pcap", false, paths);
    });
    ::usleep(100000);
    put(mountinfo, replaced_mountinfo);
    assert(!mount_swap.get().ok);
    put(mountinfo, writable_mountinfo);

    std::atomic<bool> export_cancel{false};
    auto cancelled_export = std::async(std::launch::async, [&] {
        return export_pcap(*writable_drive, captures, "capture.pcap", false, paths, &export_cancel);
    });
    ::usleep(100000);
    export_cancel = true;
    assert(!cancelled_export.get().ok);
    assert(export_pcap_isolated(*writable_drive, captures, "capture.pcap", false, paths, nullptr, 0).ok == false);
    assert(::unsetenv("MARAUDER_TEST_PCAP_PAUSE_AFTER_COPY") == 0);
    for (const auto& entry : fs::directory_iterator(mount / "Marauder" / "pcap"))
        assert(entry.path().filename().string().rfind(".pcap-export-", 0) != 0);
    put(captures / "capture.pcap", "isolated-success");
    assert(export_pcap_isolated(*writable_drive, captures, "capture.pcap", false, paths, nullptr, 5).ok);
    assert(contents(exported) == "isolated-success");

    // Cancellation after rename and destination-directory fsync must report
    // the durable commit, not a false failure.
    assert(::setenv("MARAUDER_TEST_PCAP_PAUSE_AFTER_COMMIT", "1", 1) == 0);
    std::atomic<bool> commit_cancel{false};
    auto committed_export = std::async(std::launch::async, [&] {
        return export_pcap_isolated(*writable_drive, captures, "capture.pcap", false,
                                    paths, &commit_cancel, 5);
    });
    ::usleep(150000);
    commit_cancel = true;
    assert(committed_export.get().ok);
    assert(::unsetenv("MARAUDER_TEST_PCAP_PAUSE_AFTER_COMMIT") == 0);

    const auto unsafe_home = scratch / "unsafe-home";
    fs::create_directories(unsafe_home);
    fs::create_symlink(home / "Documents", unsafe_home / "Documents");
    Paths unsafe_paths = paths;
    unsafe_paths.home = unsafe_home;
    assert(!import_html(*portal_drive, "login.HtM", 0, unsafe_paths).ok);

    fs::remove_all(scratch);
}
