// SPDX-License-Identifier: AGPL-3.0-only
#include "evil_portal.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <limits>
#include <regex>
#include <thread>
#include <utility>

#if defined(__linux__)
#include <dirent.h>
#include <fcntl.h>
#include <net/if.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace platform::evil_portal {
namespace {
namespace fs = std::filesystem;
constexpr std::size_t kMaxProtocolLine = 12288;

std::string hex_encode(const std::string& value) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (unsigned char byte : value) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return result;
}

bool hex_decode(const std::string& value, std::size_t maximum, std::string& result) {
    if ((value.size() & 1u) || value.size() > maximum * 2) return false;
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    result.clear();
    result.reserve(value.size() / 2);
    for (std::size_t i = 0; i < value.size(); i += 2) {
        const int high = nibble(value[i]), low = nibble(value[i + 1]);
        if (high < 0 || low < 0) return false;
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

bool parse_sequence(const std::string& value, std::uint64_t& result) {
    if (value.empty()) return false;
    result = 0;
    for (const unsigned char c : value) {
        if (c < '0' || c > '9') return false;
        const auto digit = static_cast<std::uint64_t>(c - '0');
        if (result > (std::numeric_limits<std::uint64_t>::max() - digit) / 10U) return false;
        result = result * 10U + digit;
    }
    return result != 0;
}

bool parse_client_count(const std::string& value, std::size_t& result) {
    if (value.empty() || value.size() > 3) return false;
    result = 0;
    for (const unsigned char c : value) {
        if (c < '0' || c > '9') return false;
        result = result * 10U + static_cast<std::size_t>(c - '0');
    }
    return result <= 256;
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t begin = 0;
    while (true) {
        const auto end = line.find('\t', begin);
        fields.push_back(line.substr(begin, end - begin));
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return fields;
}

bool html_extension(fs::path path) {
    auto extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return extension == ".html" || extension == ".htm";
}

bool within_portal_root(const fs::path& path) {
    const char* home = std::getenv("HOME");
    if (!home || !*home) return false;
    std::error_code ec;
    const auto root = fs::canonical(fs::path(home) / "Documents" / "Marauder" / "portal", ec);
    if (ec) return false;
    const auto parent = fs::canonical(path.parent_path(), ec);
    return !ec && parent == root && path.filename() != "." && path.filename() != "..";
}

#if defined(__linux__)
bool send_all(int fd, const std::string& value) {
    const char* cursor = value.data();
    std::size_t left = value.size();
    while (left) {
        const auto count = ::send(fd, cursor, left, MSG_NOSIGNAL);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        cursor += count;
        left -= static_cast<std::size_t>(count);
    }
    return true;
}

bool move_above_stdio(int& fd) {
    if (fd >= 3) return true;
    const int duplicate = ::fcntl(fd, F_DUPFD_CLOEXEC, 3);
    if (duplicate < 0) return false;
    ::close(fd);
    fd = duplicate;
    return true;
}

void close_extra_fds() {
    if (DIR* directory = ::opendir("/proc/self/fd")) {
        const int scan_fd = ::dirfd(directory);
        while (const dirent* entry = ::readdir(directory)) {
            char* end = nullptr;
            const long value = std::strtol(entry->d_name, &end, 10);
            if (end && *end == '\0' && value >= 3 && value <= std::numeric_limits<int>::max() &&
                value != scan_fd)
                ::close(static_cast<int>(value));
        }
        ::closedir(directory);
        return;
    }
    for (int fd = 3; fd < 65536; ++fd) ::close(fd);
}
#endif
} // namespace

bool supported_channel(int channel) {
    if (channel >= 1 && channel <= 14) return true;
    static constexpr int five_ghz[] = {
        32, 34, 36, 38, 40, 42, 44, 46, 48, 52, 56, 60, 64,
        100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
        149, 153, 157, 161, 165, 169, 173, 177
    };
    return std::find(std::begin(five_ghz), std::end(five_ghz), channel) != std::end(five_ghz);
}

bool validate_config(const Config& config, std::string& error) {
    error.clear();
    if (!std::regex_match(config.interface, std::regex("[A-Za-z0-9][A-Za-z0-9_.-]{0,14}"))) {
        error = "Invalid WiFi interface name";
        return false;
    }
#if defined(__linux__)
    const unsigned live_index = ::if_nametoindex(config.interface.c_str());
    if (!live_index || live_index != config.ifindex) {
        error = "WiFi interface identity changed";
        return false;
    }
#else
    if (!config.ifindex) {
        error = "Invalid WiFi interface identity";
        return false;
    }
#endif
    if (config.ssid.empty() || config.ssid.size() > 32) {
        error = "SSID must contain 1 to 32 bytes";
        return false;
    }
    if (!config.password.empty() && (config.password.size() < 8 || config.password.size() > 63)) {
        error = "WPA2 password must contain 8 to 63 bytes";
        return false;
    }
    if (!supported_channel(config.channel)) {
        error = "Unsupported 2.4 or 5 GHz channel";
        return false;
    }
    if (config.html_path.empty() || !html_extension(config.html_path) ||
        !config.html_path.is_absolute() || !within_portal_root(config.html_path)) {
        error = "Portal HTML must be a local file in the portal folder";
        return false;
    }
#if defined(__linux__)
    struct stat status {};
    if (::lstat(config.html_path.c_str(), &status) != 0 || !S_ISREG(status.st_mode) ||
        status.st_nlink != 1 || status.st_size <= 0 ||
        static_cast<std::uintmax_t>(status.st_size) > kMaxHtmlBytes) {
        error = "Portal HTML must be a regular unlinked file up to 16 MiB";
        return false;
    }
#else
    std::error_code ec;
    const auto status = fs::symlink_status(config.html_path, ec);
    const auto bytes = fs::file_size(config.html_path, ec);
    if (ec || !fs::is_regular_file(status) || !bytes || bytes > kMaxHtmlBytes) {
        error = "Portal HTML must be a regular file up to 16 MiB";
        return false;
    }
#endif
    return true;
}

Session::Session(Paths paths) : paths_(std::move(paths)) {}
Session::~Session() { stop(); }

bool Session::start(const Config& config, std::string& error) {
    stop();
    if (!validate_config(config, error)) return false;
#if !defined(__linux__)
    error = "Evil Portal sessions are available only on Linux";
    state_ = State::Error;
    status_ = error;
    return false;
#else
    if (::access(paths_.helper.c_str(), X_OK) != 0 ||
        (paths_.use_sudo && ::access(paths_.sudo.c_str(), X_OK) != 0)) {
        error = "Portal helper is not installed";
        state_ = State::Error;
        status_ = error;
        return false;
    }
    std::string request = "START\t" + hex_encode(config.interface) + "\t" +
        std::to_string(config.ifindex) + "\t" + std::to_string(config.channel) + "\t" +
        hex_encode(config.ssid) + "\t" + hex_encode(config.password) + "\t" +
        hex_encode(config.html_path.native()) + "\n";
    if (request.size() > kMaxProtocolLine) {
        error = "Portal configuration is too large";
        state_ = State::Error;
        status_ = error;
        return false;
    }
    int sockets[2]{-1, -1};
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0) {
        error = "Cannot create portal control channel";
        return false;
    }
    if (!move_above_stdio(sockets[0]) || !move_above_stdio(sockets[1])) {
        if (sockets[0] >= 0) ::close(sockets[0]);
        if (sockets[1] >= 0) ::close(sockets[1]);
        error = "Cannot secure portal control channel";
        return false;
    }
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(sockets[0]); ::close(sockets[1]);
        error = "Cannot start portal helper";
        return false;
    }
    if (pid == 0) {
        ::setpgid(0, 0);
        ::close(sockets[0]);
        ::dup2(sockets[1], STDIN_FILENO);
        ::dup2(sockets[1], STDOUT_FILENO);
        ::close(sockets[1]);
        const int null_fd = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
        if (null_fd >= 0) {
            if (null_fd != STDERR_FILENO) {
                ::dup2(null_fd, STDERR_FILENO);
                ::close(null_fd);
            } else {
                ::fcntl(STDERR_FILENO, F_SETFD, 0);
            }
        }
        close_extra_fds();
        if (paths_.use_sudo)
            ::execl(paths_.sudo.c_str(), paths_.sudo.c_str(), "-n", "--",
                    paths_.helper.c_str(), static_cast<char*>(nullptr));
        else
            ::execl(paths_.helper.c_str(), paths_.helper.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    ::setpgid(pid, pid);
    ::close(sockets[1]);
    if (!send_all(sockets[0], request)) {
        ::close(sockets[0]);
        if (::kill(-pid, SIGTERM) != 0) ::kill(pid, SIGTERM);
        int ignored{}; while (::waitpid(pid, &ignored, 0) < 0 && errno == EINTR) {}
        error = "Cannot configure portal helper";
        state_ = State::Error;
        status_ = error;
        return false;
    }
    const int flags = ::fcntl(sockets[0], F_GETFL, 0);
    if (flags < 0 || ::fcntl(sockets[0], F_SETFL, flags | O_NONBLOCK) != 0) {
        ::close(sockets[0]);
        if (::kill(-pid, SIGTERM) != 0) ::kill(pid, SIGTERM);
        int ignored{}; while (::waitpid(pid, &ignored, 0) < 0 && errno == EINTR) {}
        error = "Cannot monitor portal helper";
        return false;
    }
    channel_ = sockets[0];
    child_ = pid;
    input_.clear();
    capture_count_ = 0;
    connected_clients_ = 0;
    pending_submission_ = {EventKind::CapturedSubmission};
    pending_expected_ = 0;
    state_ = State::Starting;
    status_ = "Starting portal";
    error.clear();
    return true;
#endif
}

void Session::consume_line(const std::string& line, std::vector<Event>& events) {
    const auto fields = split_tabs(line);
    if (fields.size() == 2 && fields[0] == "CLIENTS") {
        std::size_t count{};
        if (!parse_client_count(fields[1], count)) return;
        connected_clients_ = count;
        Event event{EventKind::ClientCount};
        event.connected_clients = count;
        events.push_back(std::move(event));
        return;
    }
    if (fields.size() == 3 && fields[0] == "STATUS") {
        std::string message;
        if (!hex_decode(fields[2], 512, message)) {
            state_ = State::Error; status_ = "Invalid portal helper response";
            events.push_back({EventKind::Status, 0, "ERROR", status_});
            return;
        }
        if (fields[1] == "STARTING") state_ = State::Starting;
        else if (fields[1] == "RUNNING") state_ = State::Running;
        else if (fields[1] == "ERROR") state_ = State::Error;
        else return;
        status_ = std::move(message);
        events.push_back({EventKind::Status, 0, fields[1], status_});
        return;
    }
    if (fields.size() == 8 && fields[0] == "EVENT") {
        std::string html_name, client, name, value;
        std::uint64_t sequence{}, index_plus_one{}, total{};
        if (!parse_sequence(fields[1], sequence) || !parse_sequence(fields[2] == "0" ? "1" : fields[2], index_plus_one) ||
            !parse_sequence(fields[3], total) || total > 64 ||
            !hex_decode(fields[4], 255, html_name) || !hex_decode(fields[5], 64, client) ||
            !hex_decode(fields[6], kMaxCapturedFieldNameBytes, name) ||
            !hex_decode(fields[7], kMaxCapturedFieldValueBytes, value) || name.empty() || client.empty()) return;
        const std::uint64_t index = fields[2] == "0" ? 0 : index_plus_one;
        if (index >= total) return;
        if (index == 0) {
            if (sequence <= capture_count_) return;
            pending_submission_ = {EventKind::CapturedSubmission, sequence, {}, {},
                                   std::move(html_name), std::move(client), {}};
            pending_expected_ = static_cast<std::size_t>(total);
        } else if (pending_submission_.sequence != sequence || pending_expected_ != total ||
                   pending_submission_.fields.size() != index ||
                   pending_submission_.html_name != html_name || pending_submission_.client != client) return;
        pending_submission_.fields.push_back({std::move(name), std::move(value)});
        if (pending_submission_.fields.size() == pending_expected_) {
            capture_count_ = sequence;
            events.push_back(std::move(pending_submission_));
            pending_submission_ = {EventKind::CapturedSubmission};
            pending_expected_ = 0;
        }
        return;
    }
    if (line == "STOPPED") {
        state_ = State::Stopped;
        status_ = "Portal stopped";
        events.push_back({EventKind::Status, 0, "STOPPED", status_});
    }
}

std::vector<Event> Session::poll() {
    std::vector<Event> events;
#if defined(__linux__)
    if (channel_ >= 0) {
        char buffer[1024];
        while (true) {
            const auto count = ::read(channel_, buffer, sizeof(buffer));
            if (count > 0) input_.append(buffer, static_cast<std::size_t>(count));
            else if (count < 0 && errno == EINTR) continue;
            else if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
            else { close_channel(); break; }
            std::size_t newline{};
            while ((newline = input_.find('\n')) != std::string::npos) {
                auto line = input_.substr(0, newline);
                input_.erase(0, newline + 1);
                if (line.size() <= kMaxProtocolLine && line.find('\r') == std::string::npos)
                    consume_line(line, events);
                else {
                    state_ = State::Error;
                    status_ = "Invalid portal helper response";
                    events.push_back({EventKind::Status, 0, "ERROR", status_});
                    close_channel();
                    break;
                }
            }
            if (channel_ < 0) break;
            if (input_.size() > kMaxProtocolLine) {
                input_.clear();
                state_ = State::Error;
                status_ = "Portal helper response exceeded its limit";
                events.push_back({EventKind::Status, 0, "ERROR", status_});
                close_channel();
                break;
            }
        }
    }
    if (child_ > 0) {
        int status{};
        const auto result = ::waitpid(static_cast<pid_t>(child_), &status, WNOHANG);
        if (result == child_) {
            child_ = -1;
            close_channel();
            if (state_ != State::Stopped && state_ != State::Error) {
                state_ = State::Error;
                status_ = "Portal helper exited unexpectedly";
                events.push_back({EventKind::Status, 0, "ERROR", status_});
            }
        }
    }
#endif
    return events;
}

void Session::close_channel() {
#if defined(__linux__)
    if (channel_ >= 0) ::close(channel_);
#endif
    channel_ = -1;
}

void Session::stop() {
#if defined(__linux__)
    if (child_ > 0) {
        if (channel_ >= 0) send_all(channel_, "STOP\n");
        bool reaped = false, forced = false;
        int status{};
        // The helper restores a bounded set of addresses and routes with checked
        // command timeouts. Give that cleanup time to finish before escalating.
        for (unsigned attempt = 0; attempt < 6000 && child_ > 0; ++attempt) {
            (void)poll();
            if (child_ <= 0) { reaped = true; break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (!reaped) {
            forced = true;
            if (::kill(-static_cast<pid_t>(child_), SIGTERM) != 0)
                ::kill(static_cast<pid_t>(child_), SIGTERM);
            for (unsigned attempt = 0; attempt < 600; ++attempt) {
                const auto result = ::waitpid(static_cast<pid_t>(child_), &status, WNOHANG);
                if (result == child_ || (result < 0 && errno == ECHILD)) { reaped = true; break; }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }
        if (!reaped) {
            if (::kill(-static_cast<pid_t>(child_), SIGKILL) != 0)
                ::kill(static_cast<pid_t>(child_), SIGKILL);
            while (::waitpid(static_cast<pid_t>(child_), &status, 0) < 0 && errno == EINTR) {}
        }
        if (forced) {
            state_ = State::Error;
            status_ = "Portal cleanup did not finish normally";
        } else if (state_ != State::Error && state_ != State::Stopped) {
            state_ = State::Error;
            status_ = "Portal helper stopped without cleanup confirmation";
        }
    }
#endif
    child_ = -1;
    close_channel();
    input_.clear();
    connected_clients_ = 0;
    pending_submission_ = {EventKind::CapturedSubmission};
    pending_expected_ = 0;
}

} // namespace platform::evil_portal
