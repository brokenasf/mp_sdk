#include "ping.hpp"
#include "../headless_client/endpoint.hpp"

#include <mp/client/client_session.hpp>
#include <mp/shared/console/command_line_usage.hpp>

#include <iostream>
#include <thread>

int main(int argc, char** argv)
{
    using namespace std::chrono_literals;
    std::uint16_t port;
    if (argc != 3 || !parse_port(argv[2], port)) {
        mp::CommandLineUsage("mp_custom_client", {"ADDRESS", "PORT"}).print(std::cerr);
        return 2;
    }
    constexpr std::uint32_t token = 42;
    bool received = false;
    bool disconnected = false;
    mp::PacketRegistry packets;
    if (!example::register_ping(packets, [&](mp::PlayerId, const example::Ping& reply) {
        received = reply.token == token;
    })) return 1;

    mp::ClientCallbacks callbacks;
    callbacks.error = [](mp::Error error) { std::cerr << mp::error_message(error) << '\n'; };
    callbacks.disconnected = [&] { disconnected = true; };
    mp::ClientSession client(std::move(callbacks), std::move(packets));
    if (!client.connect(argv[1], port, "ping-example")) return 1;
    const auto deadline = std::chrono::steady_clock::now() + 6s;
    bool sent = false;
    while (!received && !disconnected && std::chrono::steady_clock::now() < deadline) {
        client.tick();
        if (client.player() && !sent) sent = client.send_packet(example::ping_packet, example::Ping{token});
        std::this_thread::sleep_for(2ms);
    }
    client.disconnect();
    const auto shutdown = std::chrono::steady_clock::now() + 1s;
    while (!disconnected && std::chrono::steady_clock::now() < shutdown) {
        client.tick();
        std::this_thread::sleep_for(2ms);
    }
    if (received) std::cout << "echo " << token << '\n';
    return received ? 0 : 1;
}
