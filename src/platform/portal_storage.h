// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <atomic>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace platform::portal {

// Bounds keep removable-media enumeration and imports predictable on the device.
constexpr std::size_t kMaxListedFiles = 256;
constexpr std::uint64_t kMaxImportBytes = 16ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kMaxCredentialCaptureBytes = 16ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMaxCredentialCaptureEntries = 256;
constexpr std::size_t kMaxCredentialCaptureFields = 64;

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

enum class PcapConflict { Skip, Rename, Replace };

struct HtmlListResult {
    bool ok{};
    std::string message;
    std::vector<HtmlFile> files;
};

struct CredentialCaptureFile {
    std::string name;
    std::uint64_t bytes{};
    std::int64_t modified{}; // Seconds since the Unix epoch.
};

struct CredentialCaptureField {
    std::string name;
    std::string value;
};

struct CredentialCaptureEntry {
    std::string timestamp;
    std::string client;
    std::string html_name;
    std::vector<CredentialCaptureField> fields;
};

struct CredentialCaptureListResult {
    bool ok{};
    std::string message;
    std::vector<CredentialCaptureFile> files;
};

struct CredentialCaptureReadResult {
    bool ok{};
    std::string message;
    std::vector<CredentialCaptureEntry> entries;
    bool truncated{};
};

struct CredentialImportResult {
    bool ok{};
    std::string message;
    std::size_t found{};
    std::size_t imported{};
};

constexpr std::uint32_t kCredentialWigleApiName = 1U << 0;
constexpr std::uint32_t kCredentialWigleTokenKey = 1U << 1;
constexpr std::uint32_t kCredentialWdgWarsApiKey = 1U << 2;
constexpr std::uint32_t kAllCredentialFields = kCredentialWigleApiName |
                                                kCredentialWigleTokenKey |
                                                kCredentialWdgWarsApiKey;

struct CredentialFieldStatus {
    std::string name;
    bool found{};
};

struct CredentialInspectResult {
    bool ok{};
    std::string message;
    std::array<CredentialFieldStatus, 3> fields{};
    std::uint32_t found_mask{};
};

std::vector<UsbMount> usb_mounts(const Paths& paths = {});
std::vector<UsbMount> usb_devices(const Paths& paths = {});
Result mount_usb(UsbMount& device, const Paths& paths = {});
// Exports a root-level .pcap capture to <USB>/Marauder/pcap. An existing file
// with the same name is atomically replaced only after the staged copy is
// synced and both source and removable-media identities are revalidated.
Result export_pcap(const UsbMount& mount, const std::filesystem::path& source_root,
                   const std::string& name, bool recording_active,
                   const Paths& paths = {}, const std::atomic<bool>* cancel = nullptr,
                   int commit_ack_fd = -1, PcapConflict conflict = PcapConflict::Replace,
                   int progress_fd = -1);
Result export_pcap_isolated(const UsbMount& mount, const std::filesystem::path& source_root,
                            const std::string& name, bool recording_active,
                            const Paths& paths = {}, const std::atomic<bool>* cancel = nullptr,
                            unsigned timeout_seconds = 120,
                            PcapConflict conflict = PcapConflict::Replace,
                            std::atomic<std::uint64_t>* progress = nullptr);
std::vector<HtmlFile> list_mount_html(const UsbMount& mount);
HtmlListResult list_mount_html_isolated(const UsbMount& mount, unsigned timeout_seconds = 15);
std::filesystem::path local_directory(const Paths& paths = {});
std::vector<HtmlFile> list_local_html(const Paths& paths = {});
std::filesystem::path credential_capture_directory(const Paths& paths = {});
CredentialCaptureListResult list_credential_captures(const Paths& paths = {});
CredentialCaptureReadResult read_credential_capture(const std::string& name,
                                                     const Paths& paths = {},
                                                     const std::atomic<bool>* cancel = nullptr);
Result delete_credential_capture(const std::string& name, const Paths& paths = {});
// Exports one app-owned evil-portal-*.jsonl capture to
// <USB>/Marauder/credentials using a descriptor-pinned atomic commit.
Result export_credential_capture(const UsbMount& mount, const std::string& name,
                                 const Paths& paths = {},
                                 const std::atomic<bool>* cancel = nullptr);

// reserve_bytes must remain available after the import completes.
Result import_html(const UsbMount& mount, const std::string& name,
                   std::uint64_t reserve_bytes, const Paths& paths = {},
                   const std::atomic<bool>* cancel = nullptr);
Result import_html_isolated(const UsbMount& mount, const std::string& name,
                            std::uint64_t reserve_bytes, const std::atomic<bool>* cancel = nullptr,
                            unsigned timeout_seconds = 60);
// Inspects exact credential filenames in the mounted drive root without opening
// or reading them. Imports only selected fields; missing and unselected fields
// never clear stored credentials. Secret values never cross helper argv/stdout.
CredentialInspectResult inspect_credentials(const UsbMount& mount, const Paths& paths = {});
CredentialInspectResult inspect_credentials_isolated(const UsbMount& mount, const Paths& paths = {},
                                                      unsigned timeout_seconds = 15);
CredentialImportResult import_credentials(const UsbMount& mount, const Paths& paths = {},
                                           std::uint32_t selected_mask = kAllCredentialFields);
CredentialImportResult import_credentials_isolated(const UsbMount& mount, const Paths& paths = {},
                                                    std::uint32_t selected_mask = kAllCredentialFields,
                                                    unsigned timeout_seconds = 15);
int portal_helper_main(int argc, char** argv);
Result delete_local_html(const std::string& name, const Paths& paths = {});

} // namespace platform::portal
