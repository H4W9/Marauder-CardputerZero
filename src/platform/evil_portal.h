// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace platform::evil_portal {

constexpr std::uintmax_t kMaxHtmlBytes = 16ULL * 1024ULL * 1024ULL;
constexpr std::size_t kMaxCapturedFieldNameBytes = 128;
constexpr std::size_t kMaxCapturedFieldValueBytes = 4096;

struct Config {
    std::string interface;
    unsigned ifindex{};
    std::string ssid;
    std::string password; // Empty selects an open network.
    int channel{};
    std::filesystem::path html_path;
};

struct Paths {
    std::filesystem::path sudo{"/usr/bin/sudo"};
    std::filesystem::path helper{"/usr/lib/marauder/evil-portal-session"};
    bool use_sudo{true};
};

enum class State { Stopped, Starting, Running, Error };

enum class EventKind { Status, ClientCount, CapturedSubmission };

struct CapturedField {
    std::string name;
    std::string value;
};

struct Event {
    EventKind kind{EventKind::Status};
    std::uint64_t sequence{};
    std::string name;  // Status state.
    std::string value; // Status message.
    std::string html_name;
    std::string client;
    std::vector<CapturedField> fields;
    std::size_t connected_clients{};
};

bool supported_channel(int channel);
bool validate_config(const Config& config, std::string& error);

class Session {
public:
    explicit Session(Paths paths = {});
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&&) = delete;
    Session& operator=(Session&&) = delete;

    bool start(const Config& config, std::string& error);
    std::vector<Event> poll();
    void stop();

    bool active() const { return child_ > 0; }
    State state() const { return state_; }
    const std::string& status() const { return status_; }
    std::uint64_t capture_count() const { return capture_count_; }
    std::size_t connected_clients() const { return connected_clients_; }

private:
    void consume_line(const std::string& line, std::vector<Event>& events);
    void close_channel();

    Paths paths_;
    int channel_{-1};
    long child_{-1};
    State state_{State::Stopped};
    std::string status_;
    std::string input_;
    std::uint64_t capture_count_{};
    std::size_t connected_clients_{};
    Event pending_submission_{EventKind::CapturedSubmission};
    std::size_t pending_expected_{};
};

} // namespace platform::evil_portal
