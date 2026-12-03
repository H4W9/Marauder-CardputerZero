// SPDX-License-Identifier: AGPL-3.0-only
#include "portal_storage.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cctype>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <linux/fs.h>
#include <sstream>
#include <set>
#include <string_view>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/types.h>
#if defined(__linux__)
#include <sys/sysmacros.h>
#endif
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace platform::portal {
namespace {
namespace fs = std::filesystem;

class Fd {
public:
    Fd() = default;
    explicit Fd(int value) : value_(value) {}
    ~Fd() { if (value_ >= 0) ::close(value_); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& other) noexcept : value_(other.value_) { other.value_ = -1; }
    Fd& operator=(Fd&& other) noexcept {
        if (this != &other) {
            if (value_ >= 0) ::close(value_);
            value_ = other.value_;
            other.value_ = -1;
        }
        return *this;
    }
    int get() const { return value_; }
    int release() { const int result = value_; value_ = -1; return result; }
    explicit operator bool() const { return value_ >= 0; }
private:
    int value_{-1};
};

std::string decode_mount_field(const std::string& value) {
    std::string decoded;
    decoded.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 3 < value.size() &&
            value[i + 1] >= '0' && value[i + 1] <= '7' &&
            value[i + 2] >= '0' && value[i + 2] <= '7' &&
            value[i + 3] >= '0' && value[i + 3] <= '7') {
            decoded.push_back(static_cast<char>((value[i + 1] - '0') * 64 +
                                                (value[i + 2] - '0') * 8 +
                                                value[i + 3] - '0'));
            i += 3;
        } else {
            decoded.push_back(value[i]);
        }
    }
    return decoded;
}

bool option_present(const std::string& options, const std::string& wanted) {
    std::size_t start = 0;
    while (start <= options.size()) {
        const auto end = options.find(',', start);
        if (options.substr(start, end - start) == wanted) return true;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return false;
}

std::string read_first_line(const fs::path& path) {
    std::ifstream input(path);
    std::string line;
    std::getline(input, line);
    return line;
}

bool usb_class_device(const fs::path& class_entry) {
    std::error_code ec;
    const auto resolved = fs::weakly_canonical(class_entry, ec);
    if (ec) return false;
    for (const auto& part : resolved) {
        const auto name = part.string();
        if (name.size() > 3 && name.rfind("usb", 0) == 0 &&
            std::all_of(name.begin() + 3, name.end(), [](unsigned char c) { return std::isdigit(c); }))
            return true;
    }
    auto current = resolved;
    while (!current.empty() && current != current.root_path()) {
        const auto subsystem = current / "subsystem";
        const auto target = fs::weakly_canonical(subsystem, ec);
        if (!ec && target.filename() == "usb") return true;
        ec.clear();
        current = current.parent_path();
    }
    return false;
}

fs::path block_for_device(const Paths& paths, const std::string& major_minor) {
    std::error_code ec;
    for (fs::directory_iterator it(paths.sys_class_block, ec), end; !ec && it != end; it.increment(ec)) {
        if (read_first_line(it->path() / "dev") == major_minor) return it->path();
    }
    return {};
}

fs::path block_for_source(const Paths& paths, const std::string& source) {
    fs::path path(source);
    std::error_code ec;
    if (path.is_absolute() && path.parent_path() != paths.dev_root) {
        const auto resolved = fs::weakly_canonical(path, ec);
        if (!ec) path = resolved;
        ec.clear();
    }
    if (path.parent_path() != paths.dev_root) return {};
    const auto candidate = paths.sys_class_block / path.filename();
    return usb_class_device(candidate) ? candidate : fs::path{};
}

std::string disk_sequence(const fs::path& class_device) {
    auto value = read_first_line(class_device / "diskseq");
    if (!value.empty()) return value;
    std::error_code ec;
    const auto resolved = fs::weakly_canonical(class_device, ec);
    return ec ? std::string{} : read_first_line(resolved.parent_path() / "diskseq");
}

std::string volume_label(const Paths& paths, const std::string& device_name) {
    std::error_code ec;
    for (fs::directory_iterator it(paths.dev_disk_by_label, ec), end; !ec && it != end; it.increment(ec)) {
        const auto target = fs::read_symlink(it->path(), ec);
        if (ec) { ec.clear(); continue; }
        if (target.filename() == device_name) return it->path().filename().string();
    }
    return device_name;
}

bool html_name(const std::string& name) {
    if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos ||
        name.find('\0') != std::string::npos || fs::path(name).filename() != name)
        return false;
    auto extension = fs::path(name).extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension == ".html" || extension == ".htm";
}

std::vector<HtmlFile> list_directory(const fs::path& root) {
    std::vector<HtmlFile> files;
    Fd root_fd(::open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!root_fd) return files;
    DIR* directory = ::fdopendir(root_fd.release());
    if (!directory) return files;
    errno = 0;
    while (files.size() < kMaxListedFiles) {
        dirent* entry = ::readdir(directory);
        if (!entry) break;
        const std::string name(entry->d_name);
        if (!html_name(name)) continue;
        struct stat status {};
        if (::fstatat(::dirfd(directory), name.c_str(), &status, AT_SYMLINK_NOFOLLOW) != 0 ||
            !S_ISREG(status.st_mode))
            continue;
        files.push_back({name, static_cast<std::uint64_t>(status.st_size),
                         static_cast<std::int64_t>(status.st_mtim.tv_sec)});
    }
    ::closedir(directory);
    std::sort(files.begin(), files.end(), [](const HtmlFile& left, const HtmlFile& right) {
        return left.name < right.name;
    });
    return files;
}

fs::path configured_home(const Paths& paths) {
    if (!paths.home.empty()) return paths.home;
    const char* home = std::getenv("HOME");
    return home && *home ? fs::path(home) : fs::path{};
}

Fd open_local_directory(const Paths& paths, bool create) {
    const auto home = configured_home(paths);
    if (home.empty()) return {};
    Fd current(::open(home.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!current) return {};
    for (const char* component : {"Documents", "Marauder", "portal"}) {
        int next = ::openat(current.get(), component, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (next < 0 && errno == ENOENT && create) {
            if (::mkdirat(current.get(), component, 0755) != 0 && errno != EEXIST) return {};
            next = ::openat(current.get(), component, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        }
        if (next < 0) return {};
        current = Fd(next);
    }
    return current;
}

Fd open_capture_directory(const Paths& paths, bool* missing = nullptr) {
    if (missing) *missing = false;
    const auto home = configured_home(paths);
    if (home.empty()) return {};
    Fd current(::open(home.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!current) return {};
    for (const char* component : {"Documents", "Marauder", "credentials"}) {
        const int next = ::openat(current.get(), component,
                                  O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (next < 0) {
            const int open_error = errno;
            if (missing && open_error == ENOENT) {
                struct stat status {};
                if (::fstatat(current.get(), component, &status, AT_SYMLINK_NOFOLLOW) != 0 &&
                    errno == ENOENT) *missing = true;
            }
            errno = open_error;
            return {};
        }
        current = Fd(next);
    }
    return current;
}

bool credential_capture_name(const std::string& name) {
    constexpr std::string_view prefix = "evil-portal-";
    constexpr std::string_view suffix = ".jsonl";
    if (name.size() <= prefix.size() + suffix.size() || name.rfind(prefix, 0) != 0 ||
        name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0 ||
        fs::path(name).filename() != name || name.find('\0') != std::string::npos) return false;
    const auto body = std::string_view(name).substr(
        prefix.size(), name.size() - prefix.size() - suffix.size());
    return std::all_of(body.begin(), body.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '-';
    });
}

void cleanup_worker_temps(pid_t pid, const Paths& paths = {}) {
    Fd directory = open_local_directory(paths, false);
    if (!directory) return;
    const int duplicate = ::dup(directory.get());
    if (duplicate < 0) return;
    DIR* entries = ::fdopendir(duplicate);
    if (!entries) { ::close(duplicate); return; }
    const auto prefix = ".portal-import-" + std::to_string(pid) + "-";
    while (auto* entry = ::readdir(entries)) {
        const std::string name(entry->d_name);
        if (name.rfind(prefix, 0) == 0) ::unlinkat(directory.get(), name.c_str(), 0);
    }
    ::closedir(entries);
}

void reap_later(pid_t child) {
    std::thread([child] {
        int status{};
        while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    }).detach();
}

Result failure(const char* message) { return {false, message}; }

bool write_all(int fd, const char* data, std::size_t size) {
    while (size > 0) {
        const ssize_t written = ::write(fd, data, size);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return false;
        data += written;
        size -= static_cast<std::size_t>(written);
    }
    return true;
}

bool same_mount(const UsbMount& expected, const Paths& paths) {
    if (expected.mount_id.empty() || expected.device_id.empty() || expected.disk_sequence.empty()) return false;
    const auto mounted = usb_mounts(paths);
    return std::any_of(mounted.begin(), mounted.end(), [&](const auto& item) {
        return item.interface == expected.interface && item.mount_path == expected.mount_path &&
               item.mount_id == expected.mount_id && item.device_id == expected.device_id &&
               item.disk_sequence == expected.disk_sequence;
    });
}

Fd open_config_directory(const Paths& paths) {
    Fd current;
    bool add_dot_config = true;
    if (paths.home.empty()) {
        if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
            current = Fd(::open(xdg, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
            add_dot_config = false;
        }
    }
    if (!current) {
        const auto home = configured_home(paths);
        if (home.empty()) return {};
        current = Fd(::open(home.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    }
    if (!current) return {};
    const auto descend = [&](const char* component) {
        int next = ::openat(current.get(), component, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (next < 0 && errno == ENOENT) {
            if (::mkdirat(current.get(), component, 0700) != 0 && errno != EEXIST) return false;
            next = ::openat(current.get(), component, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        }
        if (next < 0) return false;
        current = Fd(next);
        return true;
    };
    if (add_dot_config && !descend(".config")) return {};
    if (!descend("marauder-cardputerzero")) return {};
    if (::fchmod(current.get(), 0700) != 0) return {};
    return current;
}

struct CredentialSpec { const char* source; const char* destination; std::uint32_t mask; };
constexpr CredentialSpec kCredentials[] = {
    {"wigle_api_name", "wigle-api-name", kCredentialWigleApiName},
    {"wigle_token_key", "wigle-api-token", kCredentialWigleTokenKey},
    {"wdg_wars_api_key", "wdgwars-api-key", kCredentialWdgWarsApiKey},
};

bool valid_credential_bytes(const std::string& raw, std::string& value) {
    std::size_t end = raw.size();
    if (end >= 2 && raw[end - 2] == '\r' && raw[end - 1] == '\n') end -= 2;
    else if (end >= 1 && raw[end - 1] == '\n') --end;
    const auto newline = raw.find_first_of("\r\n");
    if (end == 0 || end > 512 || (newline != std::string::npos && newline != end)) return false;
    if (!std::all_of(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(end), [](unsigned char c) {
            return c >= 33 && c <= 126;
        })) return false;
    value.assign(raw.data(), end);
    return true;
}

bool same_file(const struct stat& before, const struct stat& after) {
    return before.st_dev == after.st_dev && before.st_ino == after.st_ino &&
           before.st_mode == after.st_mode && before.st_size == after.st_size &&
           before.st_mtim.tv_sec == after.st_mtim.tv_sec &&
           before.st_mtim.tv_nsec == after.st_mtim.tv_nsec &&
           before.st_ctim.tv_sec == after.st_ctim.tv_sec &&
           before.st_ctim.tv_nsec == after.st_ctim.tv_nsec;
}

constexpr std::size_t kMaxCredentialCaptureLineBytes = 256 * 1024;

bool valid_utf8(std::string_view value) {
    for (std::size_t i = 0; i < value.size();) {
        const auto first = static_cast<unsigned char>(value[i]);
        if (first < 0x80) { ++i; continue; }
        std::size_t length{};
        std::uint32_t codepoint{};
        if (first >= 0xc2 && first <= 0xdf) { length = 2; codepoint = first & 0x1fU; }
        else if (first >= 0xe0 && first <= 0xef) { length = 3; codepoint = first & 0x0fU; }
        else if (first >= 0xf0 && first <= 0xf4) { length = 4; codepoint = first & 0x07U; }
        else return false;
        if (i + length > value.size()) return false;
        for (std::size_t offset = 1; offset < length; ++offset) {
            const auto next = static_cast<unsigned char>(value[i + offset]);
            if ((next & 0xc0U) != 0x80U) return false;
            codepoint = (codepoint << 6U) | (next & 0x3fU);
        }
        if ((length == 3 && codepoint < 0x800U) ||
            (length == 4 && codepoint < 0x10000U) ||
            (codepoint >= 0xd800U && codepoint <= 0xdfffU) || codepoint > 0x10ffffU)
            return false;
        i += length;
    }
    return true;
}

class CaptureJsonParser {
public:
    explicit CaptureJsonParser(std::string_view input) : input_(input) {}

    bool parse(CredentialCaptureEntry& entry) {
        if (!consume('{')) return false;
        bool timestamp = false, client = false, html = false, fields = false;
        skip_space();
        if (peek('}')) return false;
        while (true) {
            std::string key;
            if (!string(key, 32) || !consume(':')) return false;
            if (key == "timestamp") {
                if (timestamp || !string(entry.timestamp, 128)) return false;
                timestamp = true;
            } else if (key == "client") {
                if (client || !string(entry.client, 64)) return false;
                client = true;
            } else if (key == "html") {
                if (html || !string(entry.html_name, 255)) return false;
                html = true;
            } else if (key == "fields") {
                if (fields || !field_object(entry.fields)) return false;
                fields = true;
            } else {
                return false;
            }
            skip_space();
            if (consume('}')) break;
            if (!consume(',')) return false;
        }
        skip_space();
        return position_ == input_.size() && timestamp && client && fields &&
               !entry.timestamp.empty() && !entry.client.empty() && !entry.fields.empty();
    }

private:
    void skip_space() {
        while (position_ < input_.size() &&
               (input_[position_] == ' ' || input_[position_] == '\t' ||
                input_[position_] == '\n' || input_[position_] == '\r')) ++position_;
    }

    bool peek(char wanted) {
        skip_space();
        return position_ < input_.size() && input_[position_] == wanted;
    }

    bool consume(char wanted) {
        skip_space();
        if (position_ >= input_.size() || input_[position_] != wanted) return false;
        ++position_;
        return true;
    }

    bool hex4(std::uint32_t& value) {
        if (position_ + 4 > input_.size()) return false;
        value = 0;
        for (unsigned i = 0; i < 4; ++i) {
            const unsigned char c = input_[position_++];
            value <<= 4U;
            if (c >= '0' && c <= '9') value |= c - '0';
            else if (c >= 'a' && c <= 'f') value |= c - 'a' + 10U;
            else if (c >= 'A' && c <= 'F') value |= c - 'A' + 10U;
            else return false;
        }
        return true;
    }

    static bool append_codepoint(std::string& output, std::uint32_t codepoint) {
        if (codepoint <= 0x7fU) output.push_back(static_cast<char>(codepoint));
        else if (codepoint <= 0x7ffU) {
            output.push_back(static_cast<char>(0xc0U | (codepoint >> 6U)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else if (codepoint <= 0xffffU && !(codepoint >= 0xd800U && codepoint <= 0xdfffU)) {
            output.push_back(static_cast<char>(0xe0U | (codepoint >> 12U)));
            output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else if (codepoint <= 0x10ffffU) {
            output.push_back(static_cast<char>(0xf0U | (codepoint >> 18U)));
            output.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else return false;
        return true;
    }

    bool string(std::string& output, std::size_t maximum) {
        skip_space();
        if (position_ >= input_.size() || input_[position_++] != '"') return false;
        output.clear();
        while (position_ < input_.size()) {
            const unsigned char c = input_[position_++];
            if (c == '"') return output.size() <= maximum && valid_utf8(output);
            if (c < 0x20U) return false;
            if (c != '\\') {
                output.push_back(static_cast<char>(c));
            } else {
                if (position_ >= input_.size()) return false;
                const char escape = input_[position_++];
                switch (escape) {
                case '"': output.push_back('"'); break;
                case '\\': output.push_back('\\'); break;
                case '/': output.push_back('/'); break;
                case 'b': output.push_back('\b'); break;
                case 'f': output.push_back('\f'); break;
                case 'n': output.push_back('\n'); break;
                case 'r': output.push_back('\r'); break;
                case 't': output.push_back('\t'); break;
                case 'u': {
                    std::uint32_t codepoint{};
                    if (!hex4(codepoint)) return false;
                    if (codepoint >= 0xd800U && codepoint <= 0xdbffU) {
                        if (position_ + 2 > input_.size() || input_[position_] != '\\' ||
                            input_[position_ + 1] != 'u') return false;
                        position_ += 2;
                        std::uint32_t low{};
                        if (!hex4(low) || low < 0xdc00U || low > 0xdfffU) return false;
                        codepoint = 0x10000U + ((codepoint - 0xd800U) << 10U) + (low - 0xdc00U);
                    } else if (codepoint >= 0xdc00U && codepoint <= 0xdfffU) return false;
                    if (!append_codepoint(output, codepoint)) return false;
                    break;
                }
                default: return false;
                }
            }
            if (output.size() > maximum) return false;
        }
        return false;
    }

    bool field_object(std::vector<CredentialCaptureField>& fields) {
        if (!consume('{')) return false;
        std::set<std::string> names;
        skip_space();
        if (consume('}')) return true;
        while (true) {
            std::string name;
            if (!string(name, 128) || name.empty() || !names.insert(name).second ||
                !consume(':') || !consume('[')) return false;
            skip_space();
            if (!consume(']')) {
                while (true) {
                    std::string value;
                    if (!string(value, 4096) || fields.size() >= kMaxCredentialCaptureFields)
                        return false;
                    fields.push_back({name, std::move(value)});
                    if (consume(']')) break;
                    if (!consume(',')) return false;
                }
            }
            if (consume('}')) break;
            if (!consume(',')) return false;
        }
        return true;
    }

    std::string_view input_;
    std::size_t position_{};
};

bool parse_capture_line(std::string_view line, CredentialCaptureEntry& entry) {
    return !line.empty() && line.size() <= kMaxCredentialCaptureLineBytes &&
           CaptureJsonParser(line).parse(entry);
}

bool pcap_name(const std::string& name) {
    if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos ||
        name.find('\0') != std::string::npos || fs::path(name).filename() != name)
        return false;
    auto extension = fs::path(name).extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension == ".pcap";
}

bool current_writable_mount(const UsbMount& expected, const Paths& paths, int root_fd = -1) {
    if (expected.mount_id.empty() || expected.device_id.empty() || expected.disk_sequence.empty() ||
        expected.mount_path.empty()) return false;
    const auto mounted = usb_mounts(paths);
    const auto found = std::find_if(mounted.begin(), mounted.end(), [&](const auto& item) {
        return item.interface == expected.interface && item.mount_path == expected.mount_path &&
               item.mount_id == expected.mount_id && item.device_id == expected.device_id &&
               item.disk_sequence == expected.disk_sequence;
    });
    if (found == mounted.end() || found->read_only) return false;
    if (root_fd < 0) return true;
    struct stat status {};
    if (::fstat(root_fd, &status) != 0) return false;
    return std::to_string(::major(status.st_dev)) + ":" + std::to_string(::minor(status.st_dev)) ==
           expected.device_id;
}

Fd open_or_create_directory_at(int parent, const char* name) {
    int child = ::openat(parent, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (child < 0 && errno == ENOENT) {
        const bool created = ::mkdirat(parent, name, 0755) == 0;
        if (!created && errno != EEXIST) return {};
        const char* fail_sync = std::getenv("MARAUDER_TEST_PCAP_FAIL_PARENT_FSYNC");
        if (created && ((fail_sync && std::string(fail_sync) == name) || ::fsync(parent) != 0))
            return {};
        child = ::openat(parent, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    }
    return Fd(child);
}

Fd open_pcap_mount_root(const UsbMount& mount, const Paths& paths) {
    Fd root(::open(mount.mount_path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!root || !current_writable_mount(mount, paths, root.get())) return {};
    return root;
}

Fd open_pcap_export_directory(int root_fd, bool create) {
    auto marauder = create ? open_or_create_directory_at(root_fd, "Marauder") :
        Fd(::openat(root_fd, "Marauder", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!marauder) return {};
    return create ? open_or_create_directory_at(marauder.get(), "pcap") :
        Fd(::openat(marauder.get(), "pcap", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
}

Fd open_credential_export_directory(int root_fd, bool create) {
    auto marauder = create ? open_or_create_directory_at(root_fd, "Marauder") :
        Fd(::openat(root_fd, "Marauder", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!marauder) return {};
    return create ? open_or_create_directory_at(marauder.get(), "credentials") :
        Fd(::openat(marauder.get(), "credentials",
                    O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
}

void cleanup_pcap_export_temps(const UsbMount& mount, const Paths& paths, pid_t pid) {
    Fd root = open_pcap_mount_root(mount, paths);
    if (!root) return;
    Fd directory = open_pcap_export_directory(root.get(), false);
    if (!directory) return;
    const int duplicate = ::dup(directory.get());
    if (duplicate < 0) return;
    DIR* entries = ::fdopendir(duplicate);
    if (!entries) { ::close(duplicate); return; }
    const auto prefix = ".pcap-export-" + std::to_string(pid) + "-";
    while (auto* entry = ::readdir(entries)) {
        const std::string name(entry->d_name);
        if (name.rfind(prefix, 0) == 0) ::unlinkat(directory.get(), name.c_str(), 0);
    }
    ::closedir(entries);
    ::fsync(directory.get());
}

constexpr const char* kCredentialJournal = ".credential-import-journal";
constexpr const char* kCredentialLock = ".credential-import-lock";
constexpr unsigned kCredentialLockAttempts = 200;

struct CredentialTransactionEntry {
    std::string destination, temporary, backup;
    bool existed{};
};

bool credential_destination(const std::string& name) {
    return std::any_of(std::begin(kCredentials), std::end(kCredentials), [&](const auto& item) {
        return name == item.destination;
    });
}

bool generated_credential_name(const std::string& name) {
    constexpr const char* prefix = ".credential-import-";
    if (name.rfind(prefix, 0) != 0 || name.size() <= std::strlen(prefix) || name.size() > 120 ||
        name.find('/') != std::string::npos || name == kCredentialJournal || name == kCredentialLock)
        return false;
    return std::all_of(name.begin() + static_cast<std::ptrdiff_t>(std::strlen(prefix)), name.end(),
                       [](unsigned char c) { return std::isalnum(c) || c == '-'; });
}

bool generated_credential_role(const std::string& name, const char* role) {
    if (!generated_credential_name(name)) return false;
    constexpr const char* prefix = ".credential-import-";
    const auto marker = name.rfind(role);
    const auto start = std::strlen(prefix);
    if (marker == std::string::npos || marker <= start) return false;
    const auto identity = name.substr(start, marker - start);
    const auto separator = identity.find('-');
    if (separator == std::string::npos || separator == 0 || separator + 1 == identity.size() ||
        identity.find('-', separator + 1) != std::string::npos ||
        !std::all_of(identity.begin(), identity.end(), [](unsigned char c) {
            return std::isdigit(c) || c == '-';
        })) return false;
    const auto index = marker + std::strlen(role);
    return index + 1 == name.size() && name[index] >= '0' &&
           name[index] < '0' + static_cast<char>(std::size(kCredentials));
}

Fd acquire_credential_lock(int directory) {
    Fd lock(::openat(directory, kCredentialLock,
                     O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600));
    if (!lock) return {};
    struct stat status {};
    if (::fstat(lock.get(), &status) != 0 || !S_ISREG(status.st_mode) ||
        ::fchmod(lock.get(), 0600) != 0) return {};
    for (unsigned attempt = 0; attempt < kCredentialLockAttempts; ++attempt) {
        if (::flock(lock.get(), LOCK_EX | LOCK_NB) == 0) return lock;
        if (errno != EINTR && errno != EWOULDBLOCK && errno != EAGAIN) return {};
        ::usleep(10000);
    }
    return {};
}

bool read_credential_journal(int directory, std::vector<CredentialTransactionEntry>& entries) {
    Fd journal(::openat(directory, kCredentialJournal, O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    if (!journal) return false;
    struct stat status {};
    if (::fstat(journal.get(), &status) != 0 || !S_ISREG(status.st_mode) ||
        status.st_size <= 0 || status.st_size > 4096) return false;
    std::string payload(static_cast<std::size_t>(status.st_size), char{});
    std::size_t offset = 0;
    while (offset < payload.size()) {
        const auto count = ::read(journal.get(), payload.data() + offset, payload.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        offset += static_cast<std::size_t>(count);
    }
    std::istringstream lines(payload);
    std::string line;
    std::set<std::string> destinations;
    std::set<std::string> generated_names;
    while (std::getline(lines, line)) {
        if (line.empty()) continue;
        std::istringstream fields(line);
        CredentialTransactionEntry entry;
        unsigned existed{};
        std::string extra;
        if (!(fields >> entry.destination >> entry.temporary >> entry.backup >> existed) ||
            (fields >> extra) || existed > 1 || !credential_destination(entry.destination) ||
            !generated_credential_role(entry.temporary, "-new-") ||
            !generated_credential_role(entry.backup, "-old-") ||
            !destinations.insert(entry.destination).second ||
            !generated_names.insert(entry.temporary).second ||
            !generated_names.insert(entry.backup).second) return false;
        entry.existed = existed != 0;
        entries.push_back(std::move(entry));
    }
    return !entries.empty() && entries.size() <= std::size(kCredentials);
}

void remove_generated_credential_files(int directory) {
    const int duplicate = ::dup(directory);
    if (duplicate < 0) return;
    DIR* files = ::fdopendir(duplicate);
    if (!files) { ::close(duplicate); return; }
    while (auto* item = ::readdir(files)) {
        const std::string name(item->d_name);
        if (generated_credential_name(name)) ::unlinkat(directory, name.c_str(), 0);
    }
    ::closedir(files);
}

bool rollback_credential_transaction(int directory,
                                     const std::vector<CredentialTransactionEntry>& entries) {
    bool ok = true;
    for (const auto& entry : entries) {
        if (entry.existed) {
            struct stat backup {};
            if (::fstatat(directory, entry.backup.c_str(), &backup, AT_SYMLINK_NOFOLLOW) != 0 ||
                !S_ISREG(backup.st_mode) ||
                ::renameat(directory, entry.backup.c_str(), directory, entry.destination.c_str()) != 0)
                ok = false;
        } else if (::unlinkat(directory, entry.destination.c_str(), 0) != 0 && errno != ENOENT) {
            ok = false;
        }
        ::unlinkat(directory, entry.temporary.c_str(), 0);
        ::unlinkat(directory, entry.backup.c_str(), 0);
    }
    if (::unlinkat(directory, kCredentialJournal, 0) != 0 && errno != ENOENT) ok = false;
    if (::fsync(directory) != 0) ok = false;
    return ok;
}

bool recover_credential_transaction(int directory) {
    struct stat journal {};
    if (::fstatat(directory, kCredentialJournal, &journal, AT_SYMLINK_NOFOLLOW) != 0) {
        if (errno != ENOENT) return false;
        remove_generated_credential_files(directory);
        return ::fsync(directory) == 0;
    }
    if (!S_ISREG(journal.st_mode)) return false;
    std::vector<CredentialTransactionEntry> entries;
    if (!read_credential_journal(directory, entries)) return false;
    return rollback_credential_transaction(directory, entries);
}

unsigned credential_failure_after_rename() {
    const char* value = std::getenv("MARAUDER_TEST_CREDENTIAL_FAIL_AFTER_RENAME");
    if (!value || !*value) return 0;
    char* end{};
    const auto parsed = std::strtoul(value, &end, 10);
    return end && !*end && parsed <= std::size(kCredentials) ? static_cast<unsigned>(parsed) : 0;
}

unsigned credential_pause_after_rename() {
    const char* value = std::getenv("MARAUDER_TEST_CREDENTIAL_PAUSE_AFTER_RENAME");
    if (!value || !*value) return 0;
    char* end{};
    const auto parsed = std::strtoul(value, &end, 10);
    return end && !*end && parsed <= std::size(kCredentials) ? static_cast<unsigned>(parsed) : 0;
}

bool credential_directory_sync_failure() {
    const char* value = std::getenv("MARAUDER_TEST_CREDENTIAL_FAIL_DIRECTORY_FSYNC");
    return value && std::strcmp(value, "1") == 0;
}

template <typename Pending>
bool install_credentials_transaction(int directory, const std::vector<Pending>& pending) {
    if (!recover_credential_transaction(directory)) return false;
    static std::atomic<unsigned long> sequence{0};
    const auto transaction = std::to_string(::getpid()) + "-" +
                             std::to_string(sequence.fetch_add(1));
    std::vector<CredentialTransactionEntry> entries;
    entries.reserve(pending.size());
    for (std::size_t index = 0; index < pending.size(); ++index) {
        CredentialTransactionEntry entry;
        entry.destination = pending[index].destination;
        entry.temporary = ".credential-import-" + transaction + "-new-" + std::to_string(index);
        entry.backup = ".credential-import-" + transaction + "-old-" + std::to_string(index);
        struct stat existing {};
        if (::fstatat(directory, entry.destination.c_str(), &existing, AT_SYMLINK_NOFOLLOW) == 0) {
            if (!S_ISREG(existing.st_mode)) return false;
            entry.existed = true;
        } else if (errno != ENOENT) return false;
        Fd output(::openat(directory, entry.temporary.c_str(),
                           O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
        if (!output || ::fchmod(output.get(), 0600) != 0 ||
            !write_all(output.get(), pending[index].value.data(), pending[index].value.size()) ||
            ::fsync(output.get()) != 0) {
            ::unlinkat(directory, entry.temporary.c_str(), 0);
            for (const auto& staged : entries) ::unlinkat(directory, staged.temporary.c_str(), 0);
            return false;
        }
        entries.push_back(std::move(entry));
    }
    for (const auto& entry : entries) {
        if (!entry.existed) continue;
        if (::linkat(directory, entry.destination.c_str(), directory, entry.backup.c_str(), 0) != 0) {
            rollback_credential_transaction(directory, entries);
            return false;
        }
        Fd backup(::openat(directory, entry.backup.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
        struct stat status {};
        if (!backup || ::fstat(backup.get(), &status) != 0 || !S_ISREG(status.st_mode) ||
            ::fchmod(backup.get(), 0600) != 0 || ::fsync(backup.get()) != 0) {
            rollback_credential_transaction(directory, entries);
            return false;
        }
    }
    if (::fsync(directory) != 0) { rollback_credential_transaction(directory, entries); return false; }
    std::string journal_payload;
    for (const auto& entry : entries) {
        journal_payload += entry.destination + " " + entry.temporary + " " + entry.backup + " " +
                           (entry.existed ? "1" : "0");
        journal_payload.push_back('\n');
    }
    Fd journal(::openat(directory, kCredentialJournal,
                        O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
    if (!journal || ::fchmod(journal.get(), 0600) != 0 ||
        !write_all(journal.get(), journal_payload.data(), journal_payload.size()) ||
        ::fsync(journal.get()) != 0 || ::fsync(directory) != 0) {
        rollback_credential_transaction(directory, entries);
        return false;
    }
    journal = Fd();
    const unsigned fail_after = credential_failure_after_rename();
    const unsigned pause_after = credential_pause_after_rename();
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& entry = entries[index];
        if (::renameat(directory, entry.temporary.c_str(), directory, entry.destination.c_str()) != 0) {
            rollback_credential_transaction(directory, entries);
            return false;
        }
        if (pause_after == index + 1) ::sleep(30);
        if (fail_after == index + 1) { rollback_credential_transaction(directory, entries); return false; }
    }
    if (credential_directory_sync_failure() || ::fsync(directory) != 0) {
        rollback_credential_transaction(directory, entries);
        return false;
    }
    if (::unlinkat(directory, kCredentialJournal, 0) != 0 || ::fsync(directory) != 0) {
        rollback_credential_transaction(directory, entries);
        return false;
    }
    for (const auto& entry : entries) ::unlinkat(directory, entry.backup.c_str(), 0);
    remove_generated_credential_files(directory);
    ::fsync(directory);
    return true;
}

void cleanup_credential_temps(pid_t, const Paths& paths) {
    Fd directory = open_config_directory(paths);
    if (!directory) return;
    Fd credential_lock = acquire_credential_lock(directory.get());
    if (credential_lock) recover_credential_transaction(directory.get());
}

} // namespace

std::vector<UsbMount> usb_mounts(const Paths& paths) {
    std::vector<UsbMount> mounts;
    std::ifstream input(paths.mountinfo);
    std::string line;
    while (std::getline(input, line)) {
        std::istringstream fields_stream(line);
        std::vector<std::string> fields;
        std::string field;
        while (fields_stream >> field) fields.push_back(field);
        const auto separator = std::find(fields.begin(), fields.end(), "-");
        if (separator == fields.end() || fields.size() < 6 || separator + 2 >= fields.end()) continue;
        const auto mount_path = fs::path(decode_mount_field(fields[4]));
        if (mount_path == fs::path("/")) continue;
        std::error_code ec;
        if (!fs::is_directory(mount_path, ec) || ec) continue;
        const std::string source = decode_mount_field(*(separator + 2));
        auto class_device = block_for_device(paths, fields[2]);
        if (class_device.empty() || !usb_class_device(class_device)) class_device = block_for_source(paths, source);
        if (class_device.empty() || !usb_class_device(class_device)) continue;
        const std::string device_name = class_device.filename().string();
        mounts.push_back({volume_label(paths, device_name), (paths.dev_root / device_name).string(), mount_path,
                          option_present(fields[5], "ro"), fields[0], read_first_line(class_device / "dev"),
                          disk_sequence(class_device)});
    }
    std::sort(mounts.begin(), mounts.end(), [](const UsbMount& left, const UsbMount& right) {
        return left.mount_path < right.mount_path;
    });
    return mounts;
}

std::vector<UsbMount> usb_devices(const Paths& paths) {
    auto devices = usb_mounts(paths);
    std::set<std::string> mounted;
    for (const auto& item : devices) mounted.insert(fs::path(item.interface).filename().string());
    std::set<std::string> partitioned;
    std::error_code ec;
    for (fs::directory_iterator it(paths.sys_class_block, ec), end; !ec && it != end; it.increment(ec)) {
        if (!usb_class_device(it->path()) || !fs::exists(it->path() / "partition", ec)) { ec.clear(); continue; }
        const auto resolved = fs::weakly_canonical(it->path(), ec);
        if (!ec) partitioned.insert(resolved.parent_path().filename().string());
        ec.clear();
    }
    for (fs::directory_iterator it(paths.sys_class_block, ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().string();
        if (mounted.count(name) || !usb_class_device(it->path())) continue;
        const bool partition = fs::exists(it->path() / "partition", ec);
        ec.clear();
        if (!partition && partitioned.count(name)) continue;
        devices.push_back({volume_label(paths, name), (paths.dev_root / name).string(), {}, false, {},
                           read_first_line(it->path() / "dev"), disk_sequence(it->path())});
    }
    std::sort(devices.begin(), devices.end(), [](const UsbMount& left, const UsbMount& right) {
        if (left.mount_path.empty() != right.mount_path.empty()) return !left.mount_path.empty();
        return left.interface < right.interface;
    });
    return devices;
}

Result mount_usb(UsbMount& device, const Paths& paths) {
    if (!device.mount_path.empty()) return {true, "USB storage ready"};
    const auto name = fs::path(device.interface).filename().string();
    if (name.empty() || device.interface != (paths.dev_root / name).string() ||
        !usb_class_device(paths.sys_class_block / name) || device.device_id.empty() || device.disk_sequence.empty() ||
        read_first_line(paths.sys_class_block / name / "dev") != device.device_id ||
        disk_sequence(paths.sys_class_block / name) != device.disk_sequence)
        return failure("Invalid or changed USB block device");
    if (!fs::is_regular_file(paths.udisksctl) && !fs::is_symlink(paths.udisksctl))
        return failure("USB mount service unavailable");
    const pid_t child = ::fork();
    if (child < 0) return failure("Could not start USB mount service");
    if (child == 0) {
        const int null_fd = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (null_fd >= 0) { ::dup2(null_fd, STDOUT_FILENO); ::dup2(null_fd, STDERR_FILENO); }
        ::execl(paths.udisksctl.c_str(), paths.udisksctl.c_str(), "mount", "--no-user-interaction",
                "-b", device.interface.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    int status{};
    bool finished = false;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        const auto result = ::waitpid(child, &status, WNOHANG);
        if (result == child) { finished = true; break; }
        if (result < 0 && errno != EINTR) return failure("USB mount service failed");
        ::usleep(100000);
    }
    if (!finished) {
        ::kill(child, SIGTERM);
        ::usleep(200000);
        if (::waitpid(child, &status, WNOHANG) == 0) {
            ::kill(child, SIGKILL);
            bool reaped = false;
            for (unsigned attempt = 0; attempt < 10; ++attempt) {
                if (::waitpid(child, &status, WNOHANG) == child) { reaped = true; break; }
                ::usleep(10000);
            }
            if (!reaped) reap_later(child);
        }
        return failure("USB mount service timed out");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) return failure("Could not mount USB storage");
    const auto mounted = usb_mounts(paths);
    const auto found = std::find_if(mounted.begin(), mounted.end(), [&](const auto& item) {
        return item.interface == device.interface && item.device_id == device.device_id &&
               item.disk_sequence == device.disk_sequence;
    });
    if (found == mounted.end()) return failure("USB storage mounted but is not accessible");
    device = *found;
    return {true, "USB storage ready"};
}

Result export_pcap(const UsbMount& mount, const fs::path& source_root,
                   const std::string& name, bool recording_active,
                   const Paths& paths, const std::atomic<bool>* cancel, int commit_ack_fd,
                   PcapConflict conflict, int progress_fd) {
    if (recording_active) return failure("Stop recording before exporting");
    if (cancel && cancel->load()) return failure("Export cancelled");
    if (!pcap_name(name)) return failure("Invalid capture filename");
    if (mount.read_only) return failure("USB storage is read-only");
    Fd mount_root = open_pcap_mount_root(mount, paths);
    if (!mount_root) return failure("USB storage changed, is read-only, or was removed");
    if (std::getenv("MARAUDER_TEST_PCAP_PAUSE_AFTER_MOUNT_OPEN")) ::usleep(300000);

    Fd source_directory(::open(source_root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!source_directory) return failure("Capture directory is unavailable");
    struct stat listed {};
    if (::fstatat(source_directory.get(), name.c_str(), &listed, AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISREG(listed.st_mode)) return failure("Capture source is not a regular file");
    Fd source(::openat(source_directory.get(), name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    if (!source) return failure("Capture file is unavailable");
    struct stat source_before {};
    if (::fstat(source.get(), &source_before) != 0 || !S_ISREG(source_before.st_mode) ||
        source_before.st_dev != listed.st_dev || source_before.st_ino != listed.st_ino ||
        source_before.st_size < 0 || source_before.st_nlink != 1)
        return failure("Capture source changed, is hard-linked, or is invalid");

    Fd destination = open_pcap_export_directory(mount_root.get(), true);
    if (!destination) return failure("Could not create USB Marauder/pcap safely");
    struct stat existing {};
    if (::fstatat(destination.get(), name.c_str(), &existing, AT_SYMLINK_NOFOLLOW) == 0) {
        if (!S_ISREG(existing.st_mode)) return failure("USB destination is not a regular file");
        if (conflict == PcapConflict::Skip) {
            if (commit_ack_fd >= 0 && !write_all(commit_ack_fd, "C\n", 2))
                return failure("PCAP skip acknowledgement failed");
            return {true, "Skipped existing PCAP"};
        }
    } else if (errno != ENOENT) return failure("Could not validate USB destination");

    struct statvfs storage {};
    if (::fstatvfs(destination.get(), &storage) != 0) return failure("Could not check USB free space");
    const auto bytes = static_cast<std::uint64_t>(source_before.st_size);
    const auto blocks = static_cast<std::uint64_t>(storage.f_bavail);
    const auto block_size = static_cast<std::uint64_t>(storage.f_frsize);
    if (block_size == 0 || (bytes / block_size + (bytes % block_size != 0)) > blocks)
        return failure("Not enough free space on USB storage");

    static std::atomic<unsigned long> sequence{0};
    std::string temporary;
    Fd output;
    for (unsigned attempt = 0; attempt < 32 && !output; ++attempt) {
        temporary = ".pcap-export-" + std::to_string(::getpid()) + "-" +
                    std::to_string(sequence.fetch_add(1));
        output = Fd(::openat(destination.get(), temporary.c_str(),
                             O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
        if (!output && errno != EEXIST) return failure("Could not stage PCAP on USB storage");
    }
    if (!output) return failure("Could not stage PCAP on USB storage");
    const auto remove_temporary = [&] { ::unlinkat(destination.get(), temporary.c_str(), 0); };
    std::array<char, 64 * 1024> buffer{};
    std::uint64_t copied = 0;
    while (copied < bytes) {
        if (cancel && cancel->load()) { remove_temporary(); return failure("Export cancelled"); }
        const auto wanted = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), bytes - copied));
        const auto count = ::read(source.get(), buffer.data(), wanted);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0 || !write_all(output.get(), buffer.data(), static_cast<std::size_t>(count))) {
            remove_temporary(); return failure("Could not copy PCAP to USB storage");
        }
        copied += static_cast<std::uint64_t>(count);
        if (progress_fd >= 0) (void)::write(progress_fd, &copied, sizeof(copied));
    }
    if (std::getenv("MARAUDER_TEST_PCAP_PAUSE_AFTER_COPY")) ::usleep(300000);
    struct stat source_after {};
    if (::fstat(source.get(), &source_after) != 0 || !same_file(source_before, source_after)) {
        remove_temporary(); return failure("Capture source changed during export");
    }
    if (::fsync(output.get()) != 0) { remove_temporary(); return failure("Could not sync staged PCAP"); }
    output = Fd();
    if (cancel && cancel->load()) { remove_temporary(); return failure("Export cancelled"); }
    if (!current_writable_mount(mount, paths, mount_root.get())) {
        remove_temporary(); return failure("USB storage changed during export");
    }
    std::string exported_name = name;
    if (conflict == PcapConflict::Replace) {
        if (::renameat(destination.get(), temporary.c_str(), destination.get(), name.c_str()) != 0) {
            remove_temporary(); return failure("Could not commit PCAP export");
        }
    } else {
        const auto stem = name.substr(0, name.size() - 5);
        bool renamed = false;
        for (unsigned suffix = 0; suffix <= 999; ++suffix) {
            exported_name = suffix ? stem + "_" + std::to_string(suffix) + ".pcap" : name;
            if (::syscall(SYS_renameat2, destination.get(), temporary.c_str(),
                          destination.get(), exported_name.c_str(), RENAME_NOREPLACE) == 0) {
                renamed = true; break;
            }
            if (errno != EEXIST || conflict == PcapConflict::Skip) break;
        }
        if (!renamed) {
            const bool collision = errno == EEXIST;
            remove_temporary();
            if (conflict == PcapConflict::Skip && collision) {
                if (commit_ack_fd >= 0 && !write_all(commit_ack_fd, "C\n", 2))
                    return failure("PCAP skip acknowledgement failed");
                return {true, "Skipped existing PCAP"};
            }
            return failure("Could not create unique USB PCAP");
        }
    }
    if (::fsync(destination.get()) != 0) return failure("PCAP exported but directory sync failed");
    if (commit_ack_fd >= 0 && !write_all(commit_ack_fd, "C\n", 2))
        return failure("PCAP export committed but acknowledgement failed");
    if (std::getenv("MARAUDER_TEST_PCAP_PAUSE_AFTER_COMMIT")) ::usleep(300000);
    return {true, "Exported " + exported_name + " to USB"};
}

Result export_pcap_isolated(const UsbMount& mount, const fs::path& source_root,
                            const std::string& name, bool recording_active,
                            const Paths& paths, const std::atomic<bool>* cancel,
                            unsigned timeout_seconds, PcapConflict conflict,
                            std::atomic<std::uint64_t>* progress) {
    if (recording_active) return failure("Stop recording before exporting");
    if (cancel && cancel->load()) return failure("Export cancelled");
    int output_pipe[2]{};
    if (::pipe(output_pipe) != 0) return failure("Could not create export worker pipe");
    int progress_pipe[2]{};
    if (::pipe(progress_pipe) != 0) {
        ::close(output_pipe[0]); ::close(output_pipe[1]);
        return failure("Could not create export progress pipe");
    }
    ::fcntl(progress_pipe[1], F_SETFL, O_NONBLOCK);
    const pid_t child = ::fork();
    if (child < 0) {
        ::close(output_pipe[0]); ::close(output_pipe[1]);
        ::close(progress_pipe[0]); ::close(progress_pipe[1]);
        return failure("Could not start PCAP export worker");
    }
    if (child == 0) {
        ::close(output_pipe[0]);
        ::close(progress_pipe[0]);
        ::dup2(output_pipe[1], STDOUT_FILENO);
        ::close(output_pipe[1]);
        const auto policy = std::to_string(static_cast<int>(conflict));
        const auto progress_fd = std::to_string(progress_pipe[1]);
        ::execl("/proc/self/exe", "/proc/self/exe", "--pcap-export-helper",
                mount.interface.c_str(), mount.mount_path.c_str(), mount.mount_id.c_str(),
                mount.device_id.c_str(), mount.disk_sequence.c_str(), source_root.c_str(), name.c_str(),
                paths.mountinfo.c_str(), paths.sys_class_block.c_str(), paths.dev_disk_by_label.c_str(),
                paths.dev_root.c_str(), policy.c_str(), progress_fd.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    ::close(output_pipe[1]);
    ::close(progress_pipe[1]);
    ::fcntl(progress_pipe[0], F_SETFL, O_NONBLOCK);
    const auto read_progress = [&] {
        std::uint64_t copied{};
        while (::read(progress_pipe[0], &copied, sizeof(copied)) == sizeof(copied))
            if (progress) progress->store(copied);
    };
    int status{};
    bool finished = false, cancelled = false;
    const unsigned attempts = std::max(1U, std::min(timeout_seconds, 3600U) * 10U);
    for (unsigned attempt = 0; attempt < attempts; ++attempt) {
        read_progress();
        const auto waited = ::waitpid(child, &status, WNOHANG);
        if (waited == child) { finished = true; break; }
        if (waited < 0 && errno != EINTR) break;
        if (cancel && cancel->load()) { cancelled = true; break; }
        ::usleep(100000);
    }
    if (!finished) {
        ::kill(child, SIGKILL);
        while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    }
    read_progress();
    ::close(progress_pipe[0]);
    std::string message;
    char buffer[256];
    while (true) {
        const auto count = ::read(output_pipe[0], buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        if (message.size() < 512) message.append(buffer, std::min<std::size_t>(count, 512 - message.size()));
    }
    ::close(output_pipe[0]);
    const bool committed = message.rfind("C\n", 0) == 0;
    if (committed) {
        message.erase(0, 2);
        return {true, message.empty() ? "Exported to USB Marauder/pcap" : message};
    }
    if (message.rfind("E\n", 0) == 0) message.erase(0, 2);
    cleanup_pcap_export_temps(mount, paths, child);
    if (cancelled) return failure("Export cancelled");
    if (!finished) return failure("PCAP export timed out");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return failure(message.empty() ? "PCAP export failed" : message.c_str());
    return failure(message.empty() ? "PCAP export failed" : message.c_str());
}

std::vector<HtmlFile> list_mount_html(const UsbMount& mount) {
    return list_directory(mount.mount_path);
}

fs::path local_directory(const Paths& paths) {
    const auto home = configured_home(paths);
    return home.empty() ? fs::path{} : home / "Documents" / "Marauder" / "portal";
}

std::vector<HtmlFile> list_local_html(const Paths& paths) {
    return list_directory(local_directory(paths));
}

fs::path credential_capture_directory(const Paths& paths) {
    const auto home = configured_home(paths);
    return home.empty() ? fs::path{} : home / "Documents" / "Marauder" / "credentials";
}

CredentialCaptureListResult list_credential_captures(const Paths& paths) {
    bool missing = false;
    Fd directory = open_capture_directory(paths, &missing);
    if (!directory) {
        if (missing) return {true, "No credential captures", {}};
        return {false, "Credential capture directory is unavailable", {}};
    }
    const int duplicate = ::dup(directory.get());
    if (duplicate < 0) return {false, "Could not list credential captures", {}};
    DIR* entries = ::fdopendir(duplicate);
    if (!entries) {
        ::close(duplicate);
        return {false, "Could not list credential captures", {}};
    }
    std::vector<CredentialCaptureFile> files;
    bool capped = false;
    int read_error = 0;
    while (true) {
        errno = 0;
        auto* item = ::readdir(entries);
        if (!item) { read_error = errno; break; }
        const std::string name(item->d_name);
        if (!credential_capture_name(name)) continue;
        struct stat status {};
        if (::fstatat(::dirfd(entries), name.c_str(), &status, AT_SYMLINK_NOFOLLOW) != 0 ||
            !S_ISREG(status.st_mode) || status.st_nlink != 1 || status.st_size < 0) continue;
        CredentialCaptureFile candidate{name, static_cast<std::uint64_t>(status.st_size),
                                        static_cast<std::int64_t>(status.st_mtim.tv_sec)};
        if (files.size() < kMaxListedFiles) {
            files.push_back(std::move(candidate));
        } else {
            capped = true;
            const auto largest = std::max_element(files.begin(), files.end(),
                [](const auto& left, const auto& right) { return left.name < right.name; });
            if (candidate.name < largest->name) *largest = std::move(candidate);
        }
    }
    ::closedir(entries);
    if (read_error != 0) return {false, "Could not list credential captures", {}};
    std::sort(files.begin(), files.end(), [](const auto& left, const auto& right) {
        return left.name < right.name;
    });
    return {true, capped ? "Showing the first 256 credential captures" :
                           (files.empty() ? "No credential captures" : "Credential captures ready"),
            std::move(files)};
}

CredentialCaptureReadResult read_credential_capture(const std::string& name, const Paths& paths,
                                                     const std::atomic<bool>* cancel) {
    if (cancel && cancel->load()) return {false, "Credential capture read cancelled", {}, false};
    if (!credential_capture_name(name))
        return {false, "Invalid credential capture filename", {}, false};
    Fd directory = open_capture_directory(paths);
    if (!directory) return {false, "Credential capture directory is unavailable", {}, false};
    struct stat listed {};
    if (::fstatat(directory.get(), name.c_str(), &listed, AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISREG(listed.st_mode) || listed.st_nlink != 1 || listed.st_size < 0 ||
        static_cast<std::uint64_t>(listed.st_size) > kMaxCredentialCaptureBytes)
        return {false, "Credential capture is unavailable or too large", {}, false};
    Fd input(::openat(directory.get(), name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    if (!input) return {false, "Credential capture is unavailable", {}, false};
    struct stat before {};
    if (::fstat(input.get(), &before) != 0 || !S_ISREG(before.st_mode) || before.st_nlink != 1 ||
        before.st_dev != listed.st_dev || before.st_ino != listed.st_ino ||
        !same_file(listed, before))
        return {false, "Credential capture changed or is unsafe", {}, false};
    std::string payload(static_cast<std::size_t>(before.st_size), char{});
    std::size_t offset = 0;
    while (offset < payload.size()) {
        if (cancel && cancel->load())
            return {false, "Credential capture read cancelled", {}, false};
        const auto count = ::read(input.get(), payload.data() + offset, payload.size() - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return {false, "Could not read credential capture", {}, false};
        offset += static_cast<std::size_t>(count);
    }
    struct stat after {};
    if (::fstat(input.get(), &after) != 0 || !same_file(before, after))
        return {false, "Credential capture changed while being read", {}, false};
    if (!payload.empty() && payload.back() != '\n')
        return {false, "Credential capture contains invalid JSONL", {}, false};

    std::vector<CredentialCaptureEntry> parsed;
    bool truncated = false;
    std::size_t start = 0;
    while (start < payload.size()) {
        if (cancel && cancel->load())
            return {false, "Credential capture read cancelled", {}, false};
        const auto end = payload.find('\n', start);
        if (end == std::string::npos) return {false, "Credential capture contains invalid JSONL", {}, false};
        CredentialCaptureEntry entry;
        if (!parse_capture_line(std::string_view(payload).substr(start, end - start), entry))
            return {false, "Credential capture contains invalid JSONL", {}, false};
        if (parsed.size() < kMaxCredentialCaptureEntries) parsed.push_back(std::move(entry));
        else truncated = true;
        start = end + 1;
    }
    if (cancel && cancel->load())
        return {false, "Credential capture read cancelled", {}, false};
    return {true, truncated ? "Showing the first 256 captured entries" :
                              (parsed.empty() ? "No captured entries" : "Credential capture ready"),
            std::move(parsed), truncated};
}

Result delete_credential_capture(const std::string& name, const Paths& paths) {
    if (!credential_capture_name(name)) return failure("Invalid credential capture filename");
    Fd directory = open_capture_directory(paths);
    if (!directory) return failure("Credential capture directory is unavailable");
    struct stat listed {};
    if (::fstatat(directory.get(), name.c_str(), &listed, AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISREG(listed.st_mode) || listed.st_nlink != 1)
        return failure("Credential capture is unavailable or unsafe");
    Fd pinned(::openat(directory.get(), name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    struct stat opened {}, current {};
    if (!pinned || ::fstat(pinned.get(), &opened) != 0 || !same_file(listed, opened) ||
        opened.st_nlink != 1 ||
        ::fstatat(directory.get(), name.c_str(), &current, AT_SYMLINK_NOFOLLOW) != 0 ||
        !same_file(opened, current) || current.st_nlink != 1)
        return failure("Credential capture changed or is unsafe");

    static std::atomic<unsigned long> sequence{0};
    std::string quarantine;
    bool moved = false;
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
        quarantine = ".credential-delete-" + std::to_string(::getpid()) + "-" +
                     std::to_string(sequence.fetch_add(1));
        if (::syscall(SYS_renameat2, directory.get(), name.c_str(), directory.get(),
                      quarantine.c_str(), RENAME_NOREPLACE) == 0) {
            moved = true;
            break;
        }
        if (errno != EEXIST) return failure("Could not quarantine credential capture for deletion");
    }
    if (!moved) return failure("Could not quarantine credential capture for deletion");
    struct stat quarantined {};
    const bool same_pinned_file =
        ::fstatat(directory.get(), quarantine.c_str(), &quarantined, AT_SYMLINK_NOFOLLOW) == 0 &&
        S_ISREG(quarantined.st_mode) && quarantined.st_nlink == 1 &&
        opened.st_dev == quarantined.st_dev && opened.st_ino == quarantined.st_ino &&
        opened.st_mode == quarantined.st_mode && opened.st_size == quarantined.st_size &&
        opened.st_mtim.tv_sec == quarantined.st_mtim.tv_sec &&
        opened.st_mtim.tv_nsec == quarantined.st_mtim.tv_nsec;
    if (!same_pinned_file) {
        (void)::syscall(SYS_renameat2, directory.get(), quarantine.c_str(), directory.get(),
                        name.c_str(), RENAME_NOREPLACE);
        (void)::fsync(directory.get());
        return failure("Credential capture changed before deletion");
    }
    if (::unlinkat(directory.get(), quarantine.c_str(), 0) != 0) {
        (void)::syscall(SYS_renameat2, directory.get(), quarantine.c_str(), directory.get(),
                        name.c_str(), RENAME_NOREPLACE);
        (void)::fsync(directory.get());
        return failure("Could not delete quarantined credential capture");
    }
    if (::fsync(directory.get()) != 0)
        return failure("Credential capture deleted but directory sync failed");
    return {true, "Credential capture deleted"};
}

Result export_credential_capture(const UsbMount& mount, const std::string& name,
                                 const Paths& paths, const std::atomic<bool>* cancel) {
    if (cancel && cancel->load()) return failure("Credential export cancelled");
    if (!credential_capture_name(name)) return failure("Invalid credential capture filename");
    if (mount.read_only) return failure("USB storage is read-only");
    Fd mount_root = open_pcap_mount_root(mount, paths);
    if (!mount_root) return failure("USB storage changed, is read-only, or was removed");
    Fd source_directory = open_capture_directory(paths);
    if (!source_directory) return failure("Credential capture directory is unavailable");
    struct stat listed {};
    if (::fstatat(source_directory.get(), name.c_str(), &listed, AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISREG(listed.st_mode) || listed.st_nlink != 1 || listed.st_size < 0 ||
        static_cast<std::uint64_t>(listed.st_size) > kMaxCredentialCaptureBytes)
        return failure("Credential capture is unavailable, unsafe, or too large");
    Fd source(::openat(source_directory.get(), name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    struct stat source_before {};
    if (!source || ::fstat(source.get(), &source_before) != 0 ||
        !same_file(listed, source_before) || source_before.st_nlink != 1)
        return failure("Credential capture changed or is unsafe");

    Fd destination = open_credential_export_directory(mount_root.get(), true);
    if (!destination) return failure("Could not create USB Marauder/credentials safely");
    struct stat existing {};
    if (::fstatat(destination.get(), name.c_str(), &existing, AT_SYMLINK_NOFOLLOW) == 0) {
        if (!S_ISREG(existing.st_mode) || existing.st_nlink != 1)
            return failure("USB credential destination is unsafe");
    } else if (errno != ENOENT) return failure("Could not validate USB credential destination");

    struct statvfs storage {};
    if (::fstatvfs(destination.get(), &storage) != 0)
        return failure("Could not check USB free space");
    const auto bytes = static_cast<std::uint64_t>(source_before.st_size);
    const auto block_size = static_cast<std::uint64_t>(storage.f_frsize);
    const auto available = static_cast<std::uint64_t>(storage.f_bavail);
    if (block_size == 0 || (bytes / block_size + (bytes % block_size != 0)) > available)
        return failure("Not enough free space on USB storage");

    static std::atomic<unsigned long> sequence{0};
    std::string temporary;
    Fd output;
    for (unsigned attempt = 0; attempt < 32 && !output; ++attempt) {
        temporary = ".credential-export-" + std::to_string(::getpid()) + "-" +
                    std::to_string(sequence.fetch_add(1));
        output = Fd(::openat(destination.get(), temporary.c_str(),
                             O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
        if (!output && errno != EEXIST) return failure("Could not stage credential capture on USB");
    }
    if (!output) return failure("Could not stage credential capture on USB");
    const auto remove_temporary = [&] { ::unlinkat(destination.get(), temporary.c_str(), 0); };
    std::array<char, 64 * 1024> buffer{};
    std::uint64_t copied = 0;
    while (copied < bytes) {
        if (cancel && cancel->load()) {
            remove_temporary();
            return failure("Credential export cancelled");
        }
        const auto wanted = static_cast<std::size_t>(
            std::min<std::uint64_t>(buffer.size(), bytes - copied));
        const auto count = ::read(source.get(), buffer.data(), wanted);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0 || !write_all(output.get(), buffer.data(), static_cast<std::size_t>(count))) {
            remove_temporary();
            return failure("Could not copy credential capture to USB");
        }
        copied += static_cast<std::uint64_t>(count);
    }
    struct stat source_after {};
    if (::fstat(source.get(), &source_after) != 0 || !same_file(source_before, source_after)) {
        remove_temporary();
        return failure("Credential capture changed during export");
    }
    if (cancel && cancel->load()) {
        remove_temporary();
        return failure("Credential export cancelled");
    }
    if (::fsync(output.get()) != 0) {
        remove_temporary();
        return failure("Could not sync staged credential capture");
    }
    output = Fd();
    if (cancel && cancel->load()) {
        remove_temporary();
        return failure("Credential export cancelled");
    }
    if (!current_writable_mount(mount, paths, mount_root.get())) {
        remove_temporary();
        return failure("USB storage changed during credential export");
    }
    struct stat commit_target {};
    if (::fstatat(destination.get(), name.c_str(), &commit_target, AT_SYMLINK_NOFOLLOW) == 0) {
        if (!S_ISREG(commit_target.st_mode) || commit_target.st_nlink != 1) {
            remove_temporary();
            return failure("USB credential destination changed or is unsafe");
        }
    } else if (errno != ENOENT) {
        remove_temporary();
        return failure("Could not revalidate USB credential destination");
    }
    struct stat source_commit {};
    if (::fstat(source.get(), &source_commit) != 0 || !same_file(source_before, source_commit)) {
        remove_temporary();
        return failure("Credential capture changed before export commit");
    }
    if (::renameat(destination.get(), temporary.c_str(), destination.get(), name.c_str()) != 0) {
        remove_temporary();
        return failure("Could not commit credential capture export");
    }
    if (::fsync(destination.get()) != 0)
        return failure("Credential capture exported but directory sync failed");
    return {true, "Credential capture exported to USB"};
}

Result import_html(const UsbMount& mount, const std::string& name,
                   std::uint64_t reserve_bytes, const Paths& paths,
                   const std::atomic<bool>* cancel) {
    if (cancel && cancel->load()) return failure("Import cancelled");
    if (!html_name(name)) return failure("Invalid portal filename");
    const auto matches_mount = [&] {
        const auto mounted = usb_mounts(paths);
        return std::any_of(mounted.begin(), mounted.end(), [&](const auto& item) {
            return item.interface == mount.interface && item.mount_path == mount.mount_path &&
                   item.mount_id == mount.mount_id && item.device_id == mount.device_id &&
                   item.disk_sequence == mount.disk_sequence;
        });
    };
    if (mount.mount_id.empty() || mount.device_id.empty() || mount.disk_sequence.empty() || !matches_mount())
        return failure("USB storage changed or was removed");
    Fd source_root(::open(mount.mount_path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!source_root) return failure("USB mount is unavailable");
    Fd source(::openat(source_root.get(), name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    if (!source) return failure("Portal file is unavailable");
    struct stat source_status {};
    if (::fstat(source.get(), &source_status) != 0 || !S_ISREG(source_status.st_mode))
        return failure("Portal source is not a regular file");
    if (source_status.st_size < 0 || static_cast<std::uint64_t>(source_status.st_size) > kMaxImportBytes)
        return failure("Portal file exceeds the 16 MiB import limit");

    Fd destination = open_local_directory(paths, true);
    if (!destination) return failure("Could not open local portal directory safely");
    struct stat existing {};
    if (::fstatat(destination.get(), name.c_str(), &existing, AT_SYMLINK_NOFOLLOW) == 0) {
        if (!S_ISREG(existing.st_mode)) return failure("Local destination is not a regular file");
    } else if (errno != ENOENT) {
        return failure("Could not validate local destination");
    }
    struct statvfs storage {};
    if (::fstatvfs(destination.get(), &storage) != 0) return failure("Could not check local storage");
    const std::uint64_t available = static_cast<std::uint64_t>(storage.f_bavail) * storage.f_frsize;
    const std::uint64_t bytes = static_cast<std::uint64_t>(source_status.st_size);
    if (available < reserve_bytes || available - reserve_bytes < bytes)
        return failure("Not enough local storage");

    static std::atomic<unsigned long> sequence{0};
    std::string temporary;
    Fd output;
    for (unsigned attempt = 0; attempt < 32 && !output; ++attempt) {
        temporary = ".portal-import-" + std::to_string(::getpid()) + "-" +
                    std::to_string(sequence.fetch_add(1));
        output = Fd(::openat(destination.get(), temporary.c_str(),
                             O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
        if (!output && errno != EEXIST) return failure("Could not create temporary portal file");
    }
    if (!output) return failure("Could not create temporary portal file");
    bool keep_temporary = true;
    auto cleanup = [&] {
        if (keep_temporary) ::unlinkat(destination.get(), temporary.c_str(), 0);
    };

    char buffer[64 * 1024];
    std::uint64_t copied = 0;
    while (copied < bytes) {
        if (cancel && cancel->load()) { cleanup(); return failure("Import cancelled"); }
        const std::size_t wanted = static_cast<std::size_t>(std::min<std::uint64_t>(sizeof(buffer), bytes - copied));
        const ssize_t count = ::read(source.get(), buffer, wanted);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0 || !write_all(output.get(), buffer, static_cast<std::size_t>(count))) {
            cleanup();
            return failure("Could not copy portal file");
        }
        copied += static_cast<std::uint64_t>(count);
    }
    struct stat final_source {};
    if (::fstat(source.get(), &final_source) != 0 || final_source.st_size != source_status.st_size ||
        final_source.st_mtim.tv_sec != source_status.st_mtim.tv_sec ||
        final_source.st_mtim.tv_nsec != source_status.st_mtim.tv_nsec) {
        cleanup();
        return failure("Portal source changed during import");
    }
    if (::fsync(output.get()) != 0) {
        cleanup();
        return failure("Could not sync imported portal");
    }
    output = Fd();
    if (cancel && cancel->load()) { cleanup(); return failure("Import cancelled"); }
    if (!matches_mount()) { cleanup(); return failure("USB storage changed during import"); }
    if (::renameat(destination.get(), temporary.c_str(), destination.get(), name.c_str()) != 0) {
        cleanup();
        return failure("Could not install imported portal");
    }
    keep_temporary = false;
    if (::fsync(destination.get()) != 0) return failure("Imported portal but could not sync its directory");
    return {true, "Portal imported"};
}

Result import_html_isolated(const UsbMount& mount, const std::string& name,
                            std::uint64_t reserve_bytes, const std::atomic<bool>* cancel,
                            unsigned timeout_seconds) {
    if (cancel && cancel->load()) return failure("Import cancelled");
    int output_pipe[2]{};
    if (::pipe(output_pipe) != 0) return failure("Could not create import worker pipe");
    const std::string reserve = std::to_string(reserve_bytes);
    const pid_t child = ::fork();
    if (child < 0) { ::close(output_pipe[0]); ::close(output_pipe[1]); return failure("Could not start import worker"); }
    if (child == 0) {
        ::close(output_pipe[0]);
        ::dup2(output_pipe[1], STDOUT_FILENO);
        ::close(output_pipe[1]);
        ::execl("/proc/self/exe", "/proc/self/exe", "--portal-import-helper",
                mount.interface.c_str(), mount.mount_path.c_str(), mount.mount_id.c_str(),
                mount.device_id.c_str(), mount.disk_sequence.c_str(), name.c_str(), reserve.c_str(),
                static_cast<char*>(nullptr));
        _exit(127);
    }
    ::close(output_pipe[1]);
    int status{};
    bool finished = false, cancelled = false, timed_out = false;
    const unsigned attempts = std::max(1U, timeout_seconds * 10U);
    for (unsigned attempt = 0; attempt < attempts; ++attempt) {
        const auto waited = ::waitpid(child, &status, WNOHANG);
        if (waited == child) { finished = true; break; }
        if (waited < 0 && errno != EINTR) break;
        if (cancel && cancel->load()) { cancelled = true; break; }
        ::usleep(100000);
    }
    if (!finished) {
        timed_out = !cancelled;
        ::kill(child, SIGKILL);
        for (unsigned attempt = 0; attempt < 10; ++attempt) {
            if (::waitpid(child, &status, WNOHANG) == child) { finished = true; break; }
            ::usleep(10000);
        }
    }
    std::string message;
    char buffer[256];
    while (finished) {
        const auto count = ::read(output_pipe[0], buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        message.append(buffer, static_cast<std::size_t>(count));
        if (message.size() > 512) { message.resize(512); break; }
    }
    ::close(output_pipe[0]);
    if (!finished || cancelled || timed_out) cleanup_worker_temps(child);
    if (!finished) reap_later(child);
    if (cancelled) return failure("Import cancelled");
    if (timed_out) return failure("Portal import timed out");
    if (!finished) return failure("Portal import worker did not stop");
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return failure(message.empty() ? "Portal import failed" : message.c_str());
    return {true, message.empty() ? "Portal imported" : message};
}

CredentialInspectResult inspect_credentials(const UsbMount& mount, const Paths& paths) {
    CredentialInspectResult result;
    for (std::size_t i = 0; i < result.fields.size(); ++i)
        result.fields[i].name = kCredentials[i].source;
    if (!same_mount(mount, paths)) {
        result.message = "USB storage changed or was removed";
        return result;
    }
    Fd source_root(::open(mount.mount_path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!source_root) { result.message = "USB mount is unavailable"; return result; }
    for (std::size_t i = 0; i < result.fields.size(); ++i) {
        struct stat status {};
        if (::fstatat(source_root.get(), kCredentials[i].source, &status, AT_SYMLINK_NOFOLLOW) != 0) {
            if (errno == ENOENT) continue;
            result.message = "Could not inspect USB credential files";
            return result;
        }
        if (!S_ISREG(status.st_mode)) {
            result.message = "USB credential source is not a regular file";
            return result;
        }
        result.fields[i].found = true;
        result.found_mask |= kCredentials[i].mask;
    }
    if (!same_mount(mount, paths)) {
        result.message = "USB storage changed during inspection";
        return result;
    }
    result.ok = true;
    result.message = result.found_mask ? "Select credentials to import" : "No credential files found";
    return result;
}

CredentialImportResult import_credentials(const UsbMount& mount, const Paths& paths,
                                           std::uint32_t selected_mask) {
    selected_mask &= kAllCredentialFields;
    if (!selected_mask) return {true, "No credentials selected", 0, 0};
    if (!same_mount(mount, paths)) return {false, "USB storage changed or was removed", 0, 0};
    Fd destination = open_config_directory(paths);
    if (!destination) return {false, "Could not open credential storage safely", 0, 0};
    Fd credential_lock = acquire_credential_lock(destination.get());
    if (!credential_lock || !recover_credential_transaction(destination.get()))
        return {false, "Could not recover credential storage safely", 0, 0};
    Fd source_root(::open(mount.mount_path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (!source_root) return {false, "USB mount is unavailable", 0, 0};

    struct Pending { const char* destination; std::string value; };
    std::vector<Pending> pending;
    for (const auto& spec : kCredentials) {
        if (!(selected_mask & spec.mask)) continue;
        struct stat listed {};
        if (::fstatat(source_root.get(), spec.source, &listed, AT_SYMLINK_NOFOLLOW) != 0) {
            if (errno == ENOENT) continue;
            return {false, "Could not inspect USB credential files", pending.size(), 0};
        }
        if (!S_ISREG(listed.st_mode))
            return {false, "USB credential source is not a regular file", pending.size() + 1, 0};
        if (listed.st_size <= 0 || listed.st_size > 514)
            return {false, "USB credential file has invalid content", pending.size() + 1, 0};
        Fd source(::openat(source_root.get(), spec.source, O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
        if (!source) return {false, "USB credential file is unavailable", pending.size() + 1, 0};
        struct stat before {};
        if (::fstat(source.get(), &before) != 0 || !S_ISREG(before.st_mode) ||
            before.st_dev != listed.st_dev || before.st_ino != listed.st_ino)
            return {false, "USB credential source changed", pending.size() + 1, 0};
        std::string raw;
        char buffer[515];
        while (raw.size() < sizeof(buffer)) {
            const ssize_t count = ::read(source.get(), buffer, sizeof(buffer) - raw.size());
            if (count < 0 && errno == EINTR) continue;
            if (count < 0) return {false, "Could not read USB credential file", pending.size() + 1, 0};
            if (count == 0) break;
            raw.append(buffer, static_cast<std::size_t>(count));
        }
        char extra{};
        ssize_t extra_count;
        do { extra_count = ::read(source.get(), &extra, 1); } while (extra_count < 0 && errno == EINTR);
        struct stat after {};
        if (extra_count != 0 || ::fstat(source.get(), &after) != 0 || !same_file(before, after))
            return {false, "USB credential source changed or is too large", pending.size() + 1, 0};
        std::string value;
        if (!valid_credential_bytes(raw, value))
            return {false, "USB credential file has invalid content", pending.size() + 1, 0};
        pending.push_back({spec.destination, std::move(value)});
    }
    if (!same_mount(mount, paths))
        return {false, "USB storage changed during credential import", pending.size(), 0};
    if (pending.empty()) return {true, "No USB credential files found", 0, 0};

    for (const auto& item : pending) {
        struct stat status {};
        if (::fstatat(destination.get(), item.destination, &status, AT_SYMLINK_NOFOLLOW) == 0) {
            if (!S_ISREG(status.st_mode))
                return {false, "Credential destination is not a regular file", pending.size(), 0};
        } else if (errno != ENOENT) {
            return {false, "Could not validate credential destination", pending.size(), 0};
        }
    }
    if (!install_credentials_transaction(destination.get(), pending))
        return {false, "Could not store imported credentials", pending.size(), 0};
    return {true, pending.size() == 1 ? "Imported 1 credential" :
            "Imported " + std::to_string(pending.size()) + " credentials", pending.size(), pending.size()};
}

namespace {
struct CredentialResponse { std::uint32_t magic, ok, found_mask, imported; };

CredentialResponse credential_helper(const UsbMount& mount, const Paths& paths,
                                     std::uint32_t selected_mask, bool inspect,
                                     unsigned timeout_seconds, std::string& error) {
    int output_pipe[2]{};
    if (::pipe(output_pipe) != 0) { error = "Could not create credential worker pipe"; return {}; }
    const pid_t child = ::fork();
    if (child < 0) {
        ::close(output_pipe[0]); ::close(output_pipe[1]);
        error = "Could not start credential worker";
        return {};
    }
    if (child == 0) {
        ::close(output_pipe[0]);
        ::dup2(output_pipe[1], STDOUT_FILENO);
        ::close(output_pipe[1]);
        const int null_fd = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (null_fd >= 0) { ::dup2(null_fd, STDERR_FILENO); if (null_fd != STDERR_FILENO) ::close(null_fd); }
        const auto home = paths.home.string();
        const auto selection = std::to_string(selected_mask & kAllCredentialFields);
        ::execl("/proc/self/exe", "/proc/self/exe", "--portal-credential-helper",
                inspect ? "inspect" : "import", selection.c_str(),
                mount.interface.c_str(), mount.mount_path.c_str(), mount.mount_id.c_str(),
                mount.device_id.c_str(), mount.disk_sequence.c_str(), paths.mountinfo.c_str(),
                paths.sys_class_block.c_str(), paths.dev_disk_by_label.c_str(), paths.dev_root.c_str(),
                home.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    ::close(output_pipe[1]);
    int status{};
    bool finished = false;
    const unsigned attempts = std::max(1U, std::min(timeout_seconds, 300U) * 10U);
    for (unsigned attempt = 0; attempt < attempts; ++attempt) {
        const auto waited = ::waitpid(child, &status, WNOHANG);
        if (waited == child) { finished = true; break; }
        if (waited < 0 && errno != EINTR) break;
        ::usleep(100000);
    }
    if (!finished) {
        ::kill(child, SIGKILL);
        for (unsigned attempt = 0; attempt < 20; ++attempt) {
            const auto waited = ::waitpid(child, &status, WNOHANG);
            if (waited == child) { finished = true; break; }
            if (waited < 0 && errno != EINTR) break;
            ::usleep(10000);
        }
        ::close(output_pipe[0]);
        cleanup_credential_temps(child, paths);
        if (!finished) reap_later(child);
        error = inspect ? "Credential inspection timed out" : "Credential import timed out";
        return {};
    }
    CredentialResponse response{};
    std::size_t received = 0;
    while (received < sizeof(response)) {
        const auto count = ::read(output_pipe[0], reinterpret_cast<char*>(&response) + received,
                                  sizeof(response) - received);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        received += static_cast<std::size_t>(count);
    }
    ::close(output_pipe[0]);
    if (!WIFEXITED(status) || received != sizeof(response) || response.magic != 0x43524544U)
        error = inspect ? "Credential inspection worker failed" : "Credential import worker failed";
    else if (!response.ok || WEXITSTATUS(status) != 0)
        error = inspect ? "USB credential inspection failed" : "USB credential import failed";
    return response;
}
} // namespace

CredentialInspectResult inspect_credentials_isolated(const UsbMount& mount, const Paths& paths,
                                                      unsigned timeout_seconds) {
    std::string error;
    const auto response = credential_helper(mount, paths, 0, true, timeout_seconds, error);
    CredentialInspectResult result;
    for (std::size_t i = 0; i < result.fields.size(); ++i) {
        result.fields[i].name = kCredentials[i].source;
        result.fields[i].found = (response.found_mask & kCredentials[i].mask) != 0;
    }
    result.ok = error.empty() && response.ok;
    result.found_mask = response.found_mask;
    result.message = result.ok ? (result.found_mask ? "Select credentials to import" :
                                  "No credential files found") : error;
    return result;
}

CredentialImportResult import_credentials_isolated(const UsbMount& mount, const Paths& paths,
                                                    std::uint32_t selected_mask,
                                                    unsigned timeout_seconds) {
    std::string error;
    const auto response = credential_helper(mount, paths, selected_mask, false, timeout_seconds, error);
    const auto found = static_cast<std::size_t>(__builtin_popcount(response.found_mask & kAllCredentialFields));
    if (!error.empty() || !response.ok)
        return {false, error.empty() ? "USB credential import failed" : error, found, response.imported};
    return {true, response.imported == 1 ? "Imported 1 credential" :
            "Imported " + std::to_string(response.imported) + " credentials", found, response.imported};
}

HtmlListResult list_mount_html_isolated(const UsbMount& mount, unsigned timeout_seconds) {
    int output_pipe[2]{};
    if (::pipe(output_pipe) != 0) return {false, "Could not create listing worker pipe", {}};
    const pid_t child = ::fork();
    if (child < 0) {
        ::close(output_pipe[0]); ::close(output_pipe[1]);
        return {false, "Could not start listing worker", {}};
    }
    if (child == 0) {
        ::close(output_pipe[0]);
        ::dup2(output_pipe[1], STDOUT_FILENO);
        ::close(output_pipe[1]);
        ::execl("/proc/self/exe", "/proc/self/exe", "--portal-list-helper",
                mount.interface.c_str(), mount.mount_path.c_str(), mount.mount_id.c_str(),
                mount.device_id.c_str(), mount.disk_sequence.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    ::close(output_pipe[1]);
    const auto flags = ::fcntl(output_pipe[0], F_GETFL, 0);
    if (flags >= 0) ::fcntl(output_pipe[0], F_SETFL, flags | O_NONBLOCK);
    std::vector<char> payload;
    const auto drain = [&] {
        char buffer[4096];
        while (true) {
            const auto count = ::read(output_pipe[0], buffer, sizeof(buffer));
            if (count > 0) payload.insert(payload.end(), buffer, buffer + count);
            else if (count < 0 && errno == EINTR) continue;
            else break;
        }
    };
    int status{};
    bool finished = false;
    const unsigned attempts = std::max(1U, timeout_seconds * 10U);
    for (unsigned attempt = 0; attempt < attempts; ++attempt) {
        drain();
        const auto waited = ::waitpid(child, &status, WNOHANG);
        if (waited == child) { finished = true; break; }
        if (waited < 0 && errno != EINTR) break;
        ::usleep(100000);
    }
    if (!finished) {
        ::kill(child, SIGKILL);
        for (unsigned attempt = 0; attempt < 10; ++attempt) {
            if (::waitpid(child, &status, WNOHANG) == child) { finished = true; break; }
            ::usleep(10000);
        }
    }
    drain();
    ::close(output_pipe[0]);
    if (!finished) { reap_later(child); return {false, "USB listing worker did not stop", {}}; }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) return {false, "Could not read USB storage", {}};
    std::size_t offset = 0;
    const auto read_value = [&](auto& value) {
        if (offset + sizeof(value) > payload.size()) return false;
        std::memcpy(&value, payload.data() + offset, sizeof(value));
        offset += sizeof(value);
        return true;
    };
    std::uint32_t count{};
    if (!read_value(count) || count > kMaxListedFiles) return {false, "Invalid USB listing response", {}};
    std::vector<HtmlFile> files;
    files.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint16_t length{}; std::uint64_t bytes{}; std::int64_t modified{};
        if (!read_value(length) || !read_value(bytes) || !read_value(modified) ||
            !length || offset + length > payload.size()) return {false, "Invalid USB listing response", {}};
        files.push_back({std::string(payload.data() + offset, length), bytes, modified});
        offset += length;
    }
    if (offset != payload.size()) return {false, "Invalid USB listing response", {}};
    return {true, files.empty() ? "No HTML files in drive root" : "Enter marks files for import", std::move(files)};
}

int portal_helper_main(int argc, char** argv) {
    if (argc == 15 && std::string(argv[1]) == "--pcap-export-helper") {
        UsbMount mount;
        mount.interface = argv[2]; mount.mount_path = argv[3]; mount.mount_id = argv[4];
        mount.device_id = argv[5]; mount.disk_sequence = argv[6];
        Paths paths;
        paths.mountinfo = argv[9]; paths.sys_class_block = argv[10];
        paths.dev_disk_by_label = argv[11]; paths.dev_root = argv[12];
        const int policy = argv[13][0] - '0';
        if (argv[13][1] || policy < 0 || policy > 2) return 64;
        char* end = nullptr;
        const long progress_fd = std::strtol(argv[14], &end, 10);
        if (!end || end == argv[14] || *end || progress_fd < 0 || progress_fd > 1024) return 64;
        const auto result = export_pcap(mount, argv[7], argv[8], false, paths, nullptr, STDOUT_FILENO,
                                        static_cast<PcapConflict>(policy), static_cast<int>(progress_fd));
        if (!result.ok) write_all(STDOUT_FILENO, "E\n", 2);
        write_all(STDOUT_FILENO, result.message.data(), result.message.size());
        return result.ok ? 0 : 2;
    }
    if (argc == 14 && std::string(argv[1]) == "--portal-credential-helper") {
        std::uint32_t selection{};
        try {
            std::size_t consumed{};
            selection = static_cast<std::uint32_t>(std::stoul(argv[3], &consumed));
            if (consumed != std::strlen(argv[3]) || (selection & ~kAllCredentialFields)) return 64;
        } catch (...) { return 64; }
        UsbMount mount;
        mount.interface = argv[4]; mount.mount_path = argv[5]; mount.mount_id = argv[6];
        mount.device_id = argv[7]; mount.disk_sequence = argv[8];
        Paths paths;
        paths.mountinfo = argv[9]; paths.sys_class_block = argv[10];
        paths.dev_disk_by_label = argv[11]; paths.dev_root = argv[12]; paths.home = argv[13];
        const bool inspect = std::string(argv[2]) == "inspect";
        if (!inspect && std::string(argv[2]) != "import") return 64;
        const auto inspected = inspect_credentials(mount, paths);
        CredentialImportResult imported;
        if (!inspect && inspected.ok) imported = import_credentials(mount, paths, selection);
        const bool ok = inspect ? inspected.ok : inspected.ok && imported.ok;
        CredentialResponse response{0x43524544U, ok ? 1U : 0U, inspected.found_mask,
                                    inspect ? 0U : static_cast<std::uint32_t>(imported.imported)};
        write_all(STDOUT_FILENO, reinterpret_cast<const char*>(&response), sizeof(response));
        return ok ? 0 : 2;
    }
    if (argc == 7 && std::string(argv[1]) == "--portal-list-helper") {
        UsbMount mount;
        mount.interface = argv[2]; mount.mount_path = argv[3]; mount.mount_id = argv[4];
        mount.device_id = argv[5]; mount.disk_sequence = argv[6];
        const auto mounted = usb_mounts();
        const bool valid = std::any_of(mounted.begin(), mounted.end(), [&](const auto& item) {
            return item.interface == mount.interface && item.mount_path == mount.mount_path &&
                   item.mount_id == mount.mount_id && item.device_id == mount.device_id &&
                   item.disk_sequence == mount.disk_sequence;
        });
        if (!valid) return 2;
        const auto files = list_mount_html(mount);
        const std::uint32_t count = static_cast<std::uint32_t>(files.size());
        if (!write_all(STDOUT_FILENO, reinterpret_cast<const char*>(&count), sizeof(count))) return 2;
        for (const auto& file : files) {
            if (file.name.empty() || file.name.size() > 65535) return 2;
            const auto length = static_cast<std::uint16_t>(file.name.size());
            if (!write_all(STDOUT_FILENO, reinterpret_cast<const char*>(&length), sizeof(length)) ||
                !write_all(STDOUT_FILENO, reinterpret_cast<const char*>(&file.bytes), sizeof(file.bytes)) ||
                !write_all(STDOUT_FILENO, reinterpret_cast<const char*>(&file.modified), sizeof(file.modified)) ||
                !write_all(STDOUT_FILENO, file.name.data(), file.name.size())) return 2;
        }
        return 0;
    }
    if (argc != 9 || std::string(argv[1]) != "--portal-import-helper") return 64;
    std::uint64_t reserve{};
    try {
        std::size_t consumed{};
        reserve = std::stoull(argv[8], &consumed);
        if (consumed != std::strlen(argv[8])) return 64;
    } catch (...) { return 64; }
    UsbMount mount;
    mount.interface = argv[2];
    mount.mount_path = argv[3];
    mount.mount_id = argv[4];
    mount.device_id = argv[5];
    mount.disk_sequence = argv[6];
    const auto result = import_html(mount, argv[7], reserve);
    write_all(STDOUT_FILENO, result.message.data(), result.message.size());
    return result.ok ? 0 : 2;
}

Result delete_local_html(const std::string& name, const Paths& paths) {
    if (!html_name(name)) return failure("Invalid portal filename");
    Fd directory = open_local_directory(paths, false);
    if (!directory) return failure("Local portal directory is unavailable");
    struct stat status {};
    if (::fstatat(directory.get(), name.c_str(), &status, AT_SYMLINK_NOFOLLOW) != 0 ||
        !S_ISREG(status.st_mode))
        return failure("Local portal file is unavailable");
    if (::unlinkat(directory.get(), name.c_str(), 0) != 0) return failure("Could not delete local portal");
    if (::fsync(directory.get()) != 0) return failure("Portal deleted but directory sync failed");
    return {true, "Portal deleted"};
}

} // namespace platform::portal
