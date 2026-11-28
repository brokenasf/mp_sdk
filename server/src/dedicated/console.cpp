#include "console.hpp"

#include <mp/shared/console/command_line_usage.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <thread>

namespace {

volatile std::sig_atomic_t stopping = 0;

void stop_signal(int) { stopping = 1; }

bool parse_unsigned(std::string_view text, unsigned& value)
{
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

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
    constexpr const char* channels[] = {"control", "chat", "state"};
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
        "[--position-limit METERS]", "[--metrics-interval SECONDS]"
    });
    mp::ServerConfig config;
    unsigned metrics_interval = 5;
    for (int i = 1; i < argc; ++i) {
        const std::string_view flag = argv[i];
        if (flag == "--help") {
            usage.print(std::cout);
            return 0;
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
        } else {
            std::cerr << "Invalid setting: " << flag << '\n';
            usage.print(std::cout);
            return 2;
        }
    }

    mp::ServerSession server(config, std::move(rules), std::move(packets));
    if (!server.start()) {
        std::cerr << "Unable to start dedicated server at " << config.bind << ':' << config.port << '\n';
        return 1;
    }
    if (running_server) *running_server = &server;
    std::signal(SIGINT, stop_signal);
    std::signal(SIGTERM, stop_signal);
    std::cout << "listening " << config.bind << ':' << server.port() << " capacity=" << config.capacity << std::endl;

    auto next_log = std::chrono::steady_clock::now() + std::chrono::seconds(metrics_interval);
    while (!stopping && server.port()) {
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
