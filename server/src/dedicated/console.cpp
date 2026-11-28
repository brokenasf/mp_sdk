#include "console.hpp"

#include <mp/shared/console/command_line_usage.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <poll.h>
#include <unistd.h>
#endif

namespace {

volatile std::sig_atomic_t stopping = 0;

void stop_signal(int) { stopping = 1; }

bool parse_unsigned(std::string_view text, unsigned& value)
{
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

class ConsoleInput {
public:
    void pump(mp::ServerSession& server)
    {
        if (ended_) return;
#ifdef _WIN32
        if (!input_ || input_ == INVALID_HANDLE_VALUE) return;
        if (console_) {
            pump_console(server);
            return;
        }
        DWORD available{};
        if (!PeekNamedPipe(input_, nullptr, 0, nullptr, &available, nullptr)) {
            finish(server);
            return;
        }
        if (!available) return;
        std::array<char, 512> bytes{};
        DWORD count{};
        if (!ReadFile(input_, bytes.data(), std::min<DWORD>(available, static_cast<DWORD>(bytes.size())),
                      &count, nullptr) || !count) {
            finish(server);
            return;
        }
#else
        pollfd input{STDIN_FILENO, POLLIN, 0};
        if (::poll(&input, 1, 0) <= 0) return;
        if (input.revents & (POLLERR | POLLNVAL)) {
            finish(server);
            return;
        }
        std::array<char, 512> bytes{};
        const auto count = ::read(STDIN_FILENO, bytes.data(), bytes.size());
        if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) return;
        if (count <= 0) {
            finish(server);
            return;
        }
#endif
        for (std::size_t i = 0; i < static_cast<std::size_t>(count); ++i) {
            if (bytes[i] == '\n') submit(server);
            else if (line_.size() < mp::max_chat_bytes + 1) line_.push_back(bytes[i]);
            else overflow_ = true;
        }
    }

private:
    void finish(mp::ServerSession& server)
    {
        submit(server);
        ended_ = true;
    }

    void submit(mp::ServerSession& server)
    {
        if (!line_.empty() && line_.back() == '\r') line_.pop_back();
        if (!overflow_ && line_ == "shutdown") {
            stopping = 1;
        } else if (overflow_ || (!line_.empty() && !server.command(line_))) {
            std::cerr << "Console command rejected\n";
        }
        line_.clear();
        overflow_ = false;
    }

#ifdef _WIN32
    void pump_console(mp::ServerSession& server)
    {
        DWORD available{};
        if (!GetNumberOfConsoleInputEvents(input_, &available) || !available) return;
        std::array<INPUT_RECORD, 64> events{};
        DWORD count{};
        if (!ReadConsoleInputW(input_, events.data(), std::min<DWORD>(available, static_cast<DWORD>(events.size())),
                               &count)) return;
        for (DWORD i = 0; i < count; ++i) {
            const auto& event = events[i];
            if (event.EventType != KEY_EVENT || !event.Event.KeyEvent.bKeyDown) continue;
            const auto& key = event.Event.KeyEvent;
            const auto value = key.uChar.UnicodeChar;
            if (value == L'\r') {
                std::array<char, mp::max_chat_bytes> bytes{};
                if (!wide_line_.empty() && !overflow_) {
                    const auto size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_line_.data(),
                        static_cast<int>(wide_line_.size()), bytes.data(), static_cast<int>(bytes.size()), nullptr, nullptr);
                    if (size > 0) line_.assign(bytes.data(), static_cast<std::size_t>(size));
                    else overflow_ = true;
                }
                submit(server);
                wide_line_.clear();
                echo(L"\r\n", 2);
            } else if (value == L'\b') {
                if (!wide_line_.empty()) {
                    wide_line_.pop_back();
                    echo(L"\b \b", 3);
                }
            } else if (value >= L' ' && value != L'\x7f') {
                if (wide_line_.size() < mp::max_chat_bytes) {
                    wide_line_.push_back(value);
                    echo(&value, 1);
                } else overflow_ = true;
            }
        }
    }

    static void echo(const wchar_t* text, DWORD size)
    {
        DWORD written{};
        WriteConsoleW(GetStdHandle(STD_OUTPUT_HANDLE), text, size, &written, nullptr);
    }

    HANDLE input_{GetStdHandle(STD_INPUT_HANDLE)};
    DWORD console_mode_{};
    bool console_{GetConsoleMode(input_, &console_mode_) != 0};
    std::wstring wide_line_;
#endif
    std::string line_;
    bool overflow_{};
    bool ended_{};
};

void print_metrics(const mp::ServerMetrics& metrics)
{
    std::uint64_t count = 0;
    std::size_t p99_ms = 0;
    const auto target = metrics.ticks - metrics.ticks / 100;
    for (; p99_ms + 1 < metrics.tick_ms_histogram.size(); ++p99_ms) {
        count += metrics.tick_ms_histogram[p99_ms];
        if (count >= target) break;
    }

    std::cout << "metrics players=" << metrics.active_players << " ticks=" << metrics.ticks
              << " tick_p99_ms_upper=" << p99_ms << " tick_max_us=" << metrics.max_tick_us
              << " tick_overruns=" << metrics.tick_overruns
              << " udp_tx_bytes=" << metrics.udp_sent_bytes << " udp_rx_bytes=" << metrics.udp_received_bytes
              << " queue_bytes=" << metrics.max_peer_queue_bytes << " queue_peak_bytes=" << metrics.peak_peer_queue_bytes
              << " receive_events_peak=" << metrics.max_receive_events;
    constexpr const char* channels[] = {"control", "chat", "state", "resources"};
    for (std::size_t i = 0; i < metrics.channels.size(); ++i) {
        const auto& data = metrics.channels[i];
        std::cout << ' ' << channels[i] << "_tx=" << data.sent_packets << '/' << data.sent_bytes
                  << ' ' << channels[i] << "_rx=" << data.received_packets << '/' << data.received_bytes;
    }
    for (std::size_t i = 1; i < metrics.rejections.size(); ++i) {
        if (metrics.rejections[i]) std::cout << " reject_" << i << '=' << metrics.rejections[i];
    }
    std::cout << std::endl;
}

}

int run_dedicated(int argc, char** argv, std::unique_ptr<mp::ServerRules> rules,
                  mp::PacketRegistry packets, mp::ServerSession** running_server)
{
    const mp::CommandLineUsage usage("server_dedicated", {
        "[--bind ADDRESS]", "[--port PORT]", "[--capacity 1..1000]",
        "[--position-limit METERS]", "[--metrics-interval SECONDS]", "[--resources CONFIG]", "[--log FILE]",
        "[--trace-packets]"
    });
    mp::ServerConfig config;
    unsigned metrics_interval = 5;
    for (int i = 1; i < argc; ++i) {
        const std::string_view flag = argv[i];
        if (flag == "--help") {
            usage.print(std::cout);
            return 0;
        }
        if (flag == "--trace-packets") {
            config.trace_packets = true;
            continue;
        }
        if (i + 1 >= argc) {
            usage.print(std::cout);
            return 2;
        }
        const std::string_view value = argv[++i];
        unsigned number;
        if (flag == "--bind" && !value.empty()) {
            config.bind = value;
        } else if (flag == "--port" && parse_unsigned(value, number) && number <= 65535) {
            config.port = static_cast<std::uint16_t>(number);
        } else if (flag == "--capacity" && parse_unsigned(value, number) && number && number <= mp::max_players) {
            config.capacity = static_cast<std::uint16_t>(number);
        } else if (flag == "--position-limit" && parse_unsigned(value, number) && number) {
            config.position_limit = static_cast<float>(number);
        } else if (flag == "--metrics-interval" && parse_unsigned(value, number) && number) {
            metrics_interval = number;
        } else if (flag == "--resources" && !value.empty()) {
            config.resource_config = std::filesystem::u8path(value.begin(), value.end());
        } else if (flag == "--log" && !value.empty()) {
            config.log_file = std::filesystem::u8path(value.begin(), value.end());
        } else {
            std::cerr << "Invalid setting: " << flag << '\n';
            usage.print(std::cout);
            return 2;
        }
    }

    mp::ServerSession server(config, std::move(rules), std::move(packets));
    if (!server.start()) {
        std::cerr << "Unable to start dedicated server at " << config.bind << ':' << config.port;
        if (!server.diagnostic().empty()) std::cerr << " — " << server.diagnostic();
        std::cerr << '\n';
        return 1;
    }
    if (running_server) *running_server = &server;
    stopping = 0;
    std::signal(SIGINT, stop_signal);
    std::signal(SIGTERM, stop_signal);
    std::cout << "listening " << config.bind << ':' << server.port() << " capacity=" << config.capacity << std::endl;

    auto next_log = std::chrono::steady_clock::now() + std::chrono::seconds(metrics_interval);
    ConsoleInput input;
    while (!stopping && server.port()) {
        if (!config.resource_config.empty()) input.pump(server);
        server.tick();
        const auto now = std::chrono::steady_clock::now();
        if (metrics_interval && now >= next_log) {
            print_metrics(server.metrics());
            next_log = now + std::chrono::seconds(metrics_interval);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    const bool interrupted = stopping != 0;
    server.stop();
    if (running_server) *running_server = nullptr;
    print_metrics(server.metrics());
    return interrupted ? 0 : 1;
}
