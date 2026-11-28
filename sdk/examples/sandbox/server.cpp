#include <mp/server/server_session.hpp>

#include <chrono>
#include <csignal>
#include <iostream>
#include <thread>
#include <utility>

namespace {

volatile std::sig_atomic_t stopping = 0;

void stop(int) { stopping = 1; }

}

int main()
{
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;

    mp::ServerConfig config;
    config.bind = "127.0.0.1";
    config.port = 0;
    config.capacity = 4;

    bool failed = false;
    mp::ServerSession* running = nullptr;
    mp::ServerCallbacks callbacks;
    callbacks.connected = [&](const mp::PlayerInfo& player) {
        mp::EntityState marker;
        marker.position[0] = 30;
        const auto owned = running->create_object(0, marker, player.id);
        std::cout << "owned " << player.id << ' ' << owned << std::endl;
        if (!owned) failed = true;
    };
    mp::ServerSession server(config, {}, {}, std::move(callbacks));
    running = &server;

    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    if (!server.start()) return 1;

    mp::EntityState marker;
    marker.position[0] = 42;
    const auto durable = server.create_object(0, marker);
    if (!durable) return 1;

    std::cout << "listening " << config.bind << ':' << server.port() << " capacity=" << config.capacity << std::endl;
    std::cout << "durable " << durable << std::endl;

    bool created = false;
    mp::EntityId temporary{};
    Clock::time_point remove_at;
    while (!stopping && !failed && server.port()) {
        server.tick();
        const auto now = Clock::now();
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
    server.stop();
    return stopping && !failed ? 0 : 1;
}
