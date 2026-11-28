#include <mp/server/server_session.hpp>

#include "movement.hpp"

#include <charconv>
#include <string_view>

#include <chrono>
#include <csignal>
#include <iostream>
#include <thread>
#include <utility>

namespace {

volatile std::sig_atomic_t stopping = 0;

void stop(int) { stopping = 1; }

class Rules final : public mp::ServerRules {
public:
    bool allow_entity_movement(const mp::PlayerInfo& player, const mp::EntityState* previous,
                               const mp::EntityState& next, std::chrono::milliseconds elapsed) override
    {
        return next.velocity[0] <= 5 &&
               ServerRules::allow_entity_movement(player, previous, next, elapsed);
    }
};

}

int main(int argc, char** argv)
{
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;

    mp::ServerConfig config;
    config.bind = "127.0.0.1";
    config.port = 0;
    config.capacity = 4;
    unsigned exit_after = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--input") {
            config.movement_mode = mp::MovementMode::input;
            config.simulate_input = sandbox::simulate;
        } else if (option == "--trace-packets") {
            config.trace_packets = true;
        } else if (option == "--snapshot-hz" && i + 1 < argc) {
            const std::string_view value = argv[++i];
            const auto result = std::from_chars(value.data(), value.data() + value.size(),
                                                config.snapshots_per_second);
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) return 2;
        } else if (option == "--resources" && i + 1 < argc) {
            config.resource_config = argv[++i];
        } else if (option == "--exit-after-clients" && i + 1 < argc) {
            const std::string_view value = argv[++i];
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), exit_after);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !exit_after) return 2;
        } else if (option == "--log" && i + 1 < argc && *argv[i + 1]) {
            config.log_file = std::filesystem::u8path(argv[++i]);
        } else {
            return 2;
        }
    }

    bool failed = false;
    mp::ServerSession* running = nullptr;
    mp::ServerCallbacks callbacks;
    unsigned disconnected = 0;
    callbacks.disconnected = [&](const mp::PlayerInfo&) { ++disconnected; };
    callbacks.connected = [&](const mp::PlayerInfo& player) {
        mp::EntityState marker;
        marker.position[0] = 30;
        const auto owned = running->create_object(0, marker, player.id);
        std::cout << "owned " << player.id << ' ' << owned << std::endl;
        if (!owned) failed = true;
    };
    mp::ServerSession server(config, std::make_unique<Rules>(), {}, std::move(callbacks));
    running = &server;

    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    if (!server.start()) {
        std::cerr << server.diagnostic() << '\n';
        return 1;
    }

    mp::EntityState marker;
    marker.position[0] = 42;
    const auto durable = server.create_object(0, marker);
    if (!durable) return 1;

    std::cout << "listening " << config.bind << ':' << server.port() << " capacity=" << config.capacity << std::endl;
    std::cout << "durable " << durable << std::endl;

    mp::ServerMetrics connected_metrics;
    bool created = false;
    mp::EntityId temporary{};
    Clock::time_point remove_at;
    auto next_measurement = Clock::now();
    while (!stopping && !failed && server.port() && (!exit_after || disconnected < exit_after)) {
        server.tick();
        const auto now = Clock::now();
        if (server.metrics().active_players >= 2) {
            connected_metrics = server.metrics();
            if (now >= next_measurement) {
                next_measurement = now + 1s;
                std::cout << "peer rtt_ms=" << connected_metrics.max_rtt_ms
                          << " loss=" << connected_metrics.max_packet_loss << std::endl;
            }
        }
        if (!created && server.metrics().active_players >= 2) {
            marker.position[0] = 13;
            temporary = server.create_object(0, marker);
            if (!temporary) return 1;
            created = true;
            remove_at = now + 3s;
            std::cout << "temporary " << temporary << std::endl;
        }
        if (temporary && now >= remove_at) {
            if (!server.destroy_object(temporary)) return 1;
            temporary = 0;
        }
        std::this_thread::sleep_for(2ms);
    }
    const auto metrics = server.metrics();
    std::cout << "sync hz=" << config.snapshots_per_second
              << " rtt_ms=" << connected_metrics.max_rtt_ms << " loss=" << connected_metrics.max_packet_loss
              << " udp_sent=" << metrics.udp_sent_bytes << " udp_received=" << metrics.udp_received_bytes
              << " full_packets=" << metrics.full_snapshot_packets << " full_bytes=" << metrics.full_snapshot_bytes
              << " delta_packets=" << metrics.delta_snapshot_packets << " delta_bytes=" << metrics.delta_snapshot_bytes
              << " peak_visible=" << metrics.peak_visible_entities << " max_tick_us=" << metrics.max_tick_us
              << " overruns=" << metrics.tick_overruns << " recoveries=" << metrics.baseline_recoveries << std::endl;
    server.stop();
    return !failed && (stopping || (exit_after && disconnected >= exit_after)) ? 0 : 1;
}
